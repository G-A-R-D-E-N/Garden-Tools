#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/audio/xwma_decoder.hpp"
#include "fo4/core/error.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"
#include "material_asset_test_support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace test_lip_file_real_suite {

namespace {

constexpr std::size_t k_target_samples = 1200;
constexpr std::size_t k_gap_measurements = 40;
constexpr double k_max_gap_seconds = 3.0;
constexpr float k_max_plausible_overshoot = 1.5f;
constexpr double k_max_clamped_cell_fraction = 1e-4;

using fo4::test::assets_common::has_suffix;

std::uint32_t block_u32(std::span<const std::byte> block, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(block[offset + i])) << (8 * i);
  return value;
}

std::size_t declared_block_size(const fo4::audio::LipAnimation& lip) {
  const bool compressed = (lip.flags & fo4::audio::k_lip_flag_compressed) != 0;
  return lip.weights.size() * sizeof(float) + (compressed ? 28 : lip.slot_count() + 12);
}

bool is_intended_rejection(const std::string& message) {
  return message.find("lip block is empty") != std::string::npos || message.find("TOM3 lip files are not supported") != std::string::npos;
}

}  // namespace

TEST(LipFileRealData, SampledShippedVoiceLipsDecodeToTheirDeclaredGrids) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4 - Voices.ba2";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "no Fallout4 - Voices.ba2 in FO4_DATA_DIR";
  const auto archive = fo4::archive::Ba2Reader::open(path);
  std::vector<std::size_t> fuz;
  for (std::size_t i = 0; i < archive.entries().size(); ++i) {
    if (has_suffix(archive.entries()[i].path, ".fuz")) fuz.push_back(i);
  }
  ASSERT_FALSE(fuz.empty());
  const auto count = std::min<std::size_t>(32, fuz.size());
  std::size_t decoded = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto index = fuz[i * fuz.size() / count];
    const auto& entry = archive.entries()[index];
    const auto bytes = archive.extract(index);
    fo4::audio::LipAnimation lip;
    try {
      lip = fo4::audio::parse_lip(bytes);
    } catch (const fo4::parse_error& error) {
      EXPECT_TRUE(is_intended_rejection(error.parse_message())) << entry.path << ": " << error.parse_message();
      continue;
    }
    ++decoded;
    const auto block = fo4::audio::fuz_lip_block(bytes);
    EXPECT_EQ(lip.weights.size(), static_cast<std::size_t>(lip.frame_count) * lip.slot_count()) << entry.path;
    EXPECT_EQ(block_u32(block, 4), declared_block_size(lip)) << entry.path;
    EXPECT_EQ(lip.modifier_count, (lip.flags & fo4::audio::k_lip_flag_has_modifiers) != 0 ? 17u : 0u) << entry.path;
    EXPECT_LE(lip.max_clamped_magnitude, k_max_plausible_overshoot) << entry.path;
    EXPECT_TRUE(std::any_of(lip.weights.begin(), lip.weights.end(), [](float weight) { return weight != 0.0f; })) << entry.path;
  }
  EXPECT_GT(decoded, 0u);
}

TEST(LipFileRealData, EveryShippedVoiceLipDecodesToItsDeclaredGrid) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto archive_path = std::filesystem::path(dir) / "Fallout4 - Voices.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "no Fallout4 - Voices.ba2 in FO4_DATA_DIR";
  }
  const auto archive = fo4::archive::read_ba2_general_file(archive_path);

  std::vector<const fo4::archive::Ba2GeneralEntry*> fuz;
  for (const auto& entry : archive.entries) {
    if (has_suffix(entry.path, ".fuz")) fuz.push_back(&entry);
  }
  ASSERT_GT(fuz.size(), 0u);
  const bool whole_archive = std::getenv("FO4_LIP_FULL") != nullptr;
  const std::size_t step = whole_archive ? 1 : std::max<std::size_t>(1, fuz.size() / k_target_samples);

  std::map<std::string, std::size_t> rejected;
  std::map<std::uint32_t, std::size_t> decoded_by_flags;
  std::size_t sampled = 0;
  std::size_t decoded = 0;
  std::size_t clamped_files = 0;
  std::size_t clamped_cells = 0;
  float worst_overshoot = 0.0f;
  std::size_t cells = 0;
  std::size_t measured = 0;
  double worst_gap = 0.0;

  for (std::size_t index = 0; index < fuz.size(); index += step) {
    const auto& entry = *fuz[index];
    ++sampled;
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    fo4::audio::LipAnimation lip;
    try {
      lip = fo4::audio::parse_lip(bytes);
    } catch (const fo4::parse_error& error) {
      const std::string message = error.parse_message();
      ++rejected[message];
      EXPECT_TRUE(is_intended_rejection(message)) << entry.path << ": " << message;
      continue;
    }
    ++decoded;
    ++decoded_by_flags[lip.flags];
    const auto block = fo4::audio::fuz_lip_block(bytes);
    EXPECT_EQ(lip.weights.size(), static_cast<std::size_t>(lip.frame_count) * lip.slot_count()) << entry.path;
    EXPECT_EQ(block_u32(block, 4), declared_block_size(lip)) << entry.path;
    EXPECT_EQ(lip.modifier_count, (lip.flags & fo4::audio::k_lip_flag_has_modifiers) != 0 ? 17u : 0u) << entry.path;
    cells += lip.weights.size();
    clamped_cells += lip.clamped_cells;
    if (lip.clamped_cells != 0) {
      ++clamped_files;
      worst_overshoot = std::max(worst_overshoot, lip.max_clamped_magnitude);
      std::cout << "clamped " << lip.clamped_cells << " cells (max magnitude " << lip.max_clamped_magnitude << ") in " << entry.path << '\n';
      EXPECT_LE(lip.max_clamped_magnitude, k_max_plausible_overshoot) << entry.path;
    }
    EXPECT_TRUE(std::any_of(lip.weights.begin(), lip.weights.end(), [](float weight) { return weight != 0.0f; })) << entry.path;

    if (measured < k_gap_measurements && decoded % 25 == 1) {
      const auto container = fo4::audio::parse_sound_container(bytes);
      const auto pcm = fo4::audio::decode_xwma(bytes);
      const double audio = static_cast<double>(pcm.samples.size()) / pcm.channels / pcm.sample_rate;
      const double lip_seconds = (static_cast<double>(lip.frame_count) + lip.preroll_frames) / fo4::audio::k_lip_frames_per_second;
      const double gap = lip_seconds - audio;
      std::cout << entry.path << " flags " << lip.flags << " frames " << lip.frame_count << " preroll " << lip.preroll_frames
                << " lip_s " << lip_seconds << " raw_s " << lip.frame_count / 30.0 << " audio_s " << audio << " gap " << gap << '\n';
      worst_gap = std::max(worst_gap, std::abs(gap));
      EXPECT_LT(std::abs(gap), k_max_gap_seconds) << entry.path;
      EXPECT_EQ(container.lip_size, block.size()) << entry.path;
      ++measured;
    }
  }

  std::cout << "archive fuz " << fuz.size() << " step " << step << " sampled " << sampled << " decoded " << decoded << " rejected "
            << sampled - decoded << " clamped files " << clamped_files << " clamped cells " << clamped_cells << " of " << cells << " worst overshoot " << worst_overshoot
            << " worst gap " << worst_gap << '\n';
  for (const auto& [flags, count] : decoded_by_flags) std::cout << "decoded flags " << flags << ": " << count << '\n';
  for (const auto& [reason, count] : rejected) std::cout << "rejected: " << reason << ": " << count << '\n';

  EXPECT_EQ(sampled, decoded + [&] {
    std::size_t total = 0;
    for (const auto& item : rejected) total += item.second;
    return total;
  }());
  EXPECT_GT(decoded, 0u);
  EXPECT_LE(static_cast<double>(clamped_cells), static_cast<double>(cells) * k_max_clamped_cell_fraction);
}

TEST(LipFileRealData, WritingAParsedShippedVoiceLipReproducesItsBytes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4 - Voices.ba2";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "no Fallout4 - Voices.ba2 in FO4_DATA_DIR";
  const auto archive = fo4::archive::Ba2Reader::open(path);
  std::vector<std::size_t> fuz;
  for (std::size_t i = 0; i < archive.entries().size(); ++i) {
    if (has_suffix(archive.entries()[i].path, ".fuz")) fuz.push_back(i);
  }
  ASSERT_FALSE(fuz.empty());
  const std::size_t step =
      std::getenv("FO4_LIP_FULL") != nullptr ? 1 : std::max<std::size_t>(1, fuz.size() / k_target_samples);

  std::map<std::uint32_t, std::size_t> by_shape;
  std::size_t written = 0;
  std::size_t clamped = 0;
  for (std::size_t i = 0; i < fuz.size(); i += step) {
    const auto& entry = archive.entries()[fuz[i]];
    const auto bytes = archive.extract(fuz[i]);
    fo4::audio::LipAnimation lip;
    try {
      lip = fo4::audio::parse_lip(bytes);
    } catch (const fo4::parse_error& error) {
      EXPECT_TRUE(is_intended_rejection(error.parse_message())) << entry.path << ": " << error.parse_message();
      continue;
    }
    if (lip.clamped_cells != 0) {
      ++clamped;
      continue;
    }
    if ((lip.flags & fo4::audio::k_lip_flag_compressed) == 0) continue;
    const auto block = fo4::audio::fuz_lip_block(bytes);
    const auto again = fo4::audio::write_lip(lip);
    ++written;
    ++by_shape[lip.header_shape];
    ASSERT_EQ(again.size(), block.size()) << entry.path;
    const auto mismatch = std::mismatch(again.begin(), again.end(), block.begin());
    EXPECT_TRUE(mismatch.first == again.end()) << entry.path << " first differing byte " << (mismatch.first - again.begin());
    EXPECT_EQ(fo4::audio::parse_lip(again), lip) << entry.path;
  }
  for (const auto& [shape, count] : by_shape) std::cout << "written header shape " << shape << ": " << count << '\n';
  std::cout << "lip write: " << written << " byte-exact candidates, " << clamped << " skipped as clamped on read\n";
  EXPECT_GT(written, 0u);
}

}  // namespace test_lip_file_real_suite

namespace test_lip_morph_real_suite {

namespace {

fo4::nif::TriFile read_head(const fo4::archive::Ba2GeneralArchive& archive, const char* entry_path) {
  const auto* entry = fo4::archive::find_ba2_general_entry(archive, entry_path);
  EXPECT_NE(entry, nullptr) << entry_path;
  if (entry == nullptr) return {};
  return fo4::nif::parse_tri(fo4::archive::extract_ba2_general_entry(*entry));
}

}  // namespace

TEST(LipMorphRealData, EveryRecipeMorphExistsOnTheShippedMaleAndFemaleHeads) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto* archive = fo4::test::shared_meshes_archive(dir);
  if (archive == nullptr) GTEST_SKIP() << "no Fallout4 - Meshes.ba2 in FO4_DATA_DIR";

  const char* heads[] = {"Meshes\\Actors\\Character\\CharacterAssets\\BaseMaleHead.tri",
                         "Meshes\\Actors\\Character\\CharacterAssets\\BaseFemaleHead.tri"};
  std::set<std::string> used;
  for (std::uint32_t slot = 0; slot < fo4::audio::k_lip_phoneme_count; ++slot) {
    for (const auto& morph : fo4::audio::lip_slot_morphs(slot)) used.emplace(morph.morph);
  }
  std::size_t slots_driving_morphs = 0;
  for (std::uint32_t slot = 0; slot < fo4::audio::k_lip_phoneme_count; ++slot) {
    if (!fo4::audio::lip_slot_morphs(slot).empty()) ++slots_driving_morphs;
  }
  for (const char* head : heads) {
    const auto tri = read_head(*archive, head);
    ASSERT_GT(tri.morphs.size(), 0u) << head;
    for (const auto& name : used) EXPECT_NE(tri.find(name), nullptr) << head << " lacks " << name;
    std::cout << head << ": " << tri.vertex_count << " vertices, " << tri.morphs.size() << " morphs, " << used.size()
              << " recipe morphs all present, " << slots_driving_morphs << "/43 slots drive morphs\n";
  }
  EXPECT_EQ(slots_driving_morphs, 40u);
}

TEST(LipMorphRealData, TheEmbeddedSlotNamesAndVisemeRowsAreTheDefaultRacePhtnAndPhwt) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "no Fallout4.esm in FO4_DATA_DIR";
  auto plugin = fo4::read_plugin_file(path);

  const auto race = fo4::Signature::from_string("RACE");
  const auto edid = fo4::Signature::from_string("EDID");
  const auto phtn = fo4::Signature::from_string("PHTN");
  const auto phwt = fo4::Signature::from_string("PHWT");
  constexpr std::uint32_t kRowStride = 43;
  std::vector<std::string> names;
  std::vector<float> weights;
  std::size_t default_races = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != race) return;
    bool is_default = false;
    for (const auto& sub : record.subrecords) {
      if (sub.signature != edid) continue;
      const std::string text(reinterpret_cast<const char*>(sub.data.data()), sub.data.size());
      is_default = text.compare(0, 11, "DefaultRace") == 0 && (text.size() == 11 || text[11] == 0);
    }
    if (!is_default) return;
    ++default_races;
    for (const auto& sub : record.subrecords) {
      if (sub.signature == phtn) {
        std::string text(reinterpret_cast<const char*>(sub.data.data()), sub.data.size());
        text.resize(text.find(static_cast<char>(0)) == std::string::npos ? text.size() : text.find(static_cast<char>(0)));
        names.push_back(text);
      } else if (sub.signature == phwt) {
        ASSERT_EQ(sub.data.size() % sizeof(float), 0u);
        const auto old = weights.size();
        weights.resize(old + sub.data.size() / sizeof(float));
        std::memcpy(weights.data() + old, sub.data.data(), sub.data.size());
      }
    }
  });
  ASSERT_EQ(default_races, 1u);
  ASSERT_EQ(names.size(), static_cast<std::size_t>(fo4::audio::k_lip_phoneme_count));
  ASSERT_EQ(weights.size(), static_cast<std::size_t>(fo4::audio::k_lip_phoneme_count) * kRowStride);
  for (std::uint32_t slot = 0; slot < fo4::audio::k_lip_phoneme_count; ++slot) {
    EXPECT_EQ(fo4::audio::lip_phoneme_name(slot), names[slot]) << slot;
    std::vector<float> row(fo4::audio::k_lip_viseme_count, 0.0f);
    for (const auto& entry : fo4::audio::lip_slot_visemes(slot)) row[entry.viseme] = entry.weight;
    for (std::uint32_t viseme = 0; viseme < fo4::audio::k_lip_viseme_count; ++viseme) {
      EXPECT_FLOAT_EQ(row[viseme], weights[slot * kRowStride + viseme]) << names[slot] << " viseme " << viseme;
    }
    for (std::uint32_t column = fo4::audio::k_lip_viseme_count; column < kRowStride; ++column) {
      EXPECT_EQ(weights[slot * kRowStride + column], 0.0f) << names[slot] << " column " << column;
    }
  }
}

}  // namespace test_lip_morph_real_suite

namespace test_sound_pcm_real_suite {

TEST(SoundPcmRealData, SoundDescriptorFilesDecodeThroughTheResolverAsWavAndXwma) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const std::filesystem::path data{dir};
  const auto master = data / "Fallout4.esm";
  const auto sounds = data / "Fallout4 - Sounds.ba2";
  if (!std::filesystem::exists(master) || !std::filesystem::exists(sounds)) {
    GTEST_SKIP() << "no Fallout4.esm or Fallout4 - Sounds.ba2 in FO4_DATA_DIR";
  }
  const std::filesystem::path plugins[] = {master};
  const auto env = fo4::env::Environment::load(plugins);
  const std::filesystem::path archives[] = {sounds};
  const auto assets = fo4::archive::AssetResolver::open(data, archives);

  std::size_t wav = 0, xwma = 0, missing = 0, seen = 0;
  for (const auto* ref : env.plugin_records(0)) {
    if (wav >= 12 && xwma >= 12) break;
    if (ref->record->header.signature.to_string() != "SNDR") continue;
    const auto descriptor = fo4::env::decode_sound_descriptor(env, *ref);
    for (const auto file : descriptor.files) {
      if (++seen % 13 != 0) continue;
      SCOPED_TRACE(std::string(file));
      const auto sound = fo4::audio::read_sound(assets, file);
      if (!sound) {
        ++missing;
        continue;
      }
      const auto& pcm = sound->pcm;
      EXPECT_TRUE(pcm.bits_per_sample == 8 || pcm.bits_per_sample == 16);
      EXPECT_GE(pcm.channels, 1u);
      EXPECT_LE(pcm.channels, 2u);
      EXPECT_GE(pcm.sample_rate, 4000u);
      EXPECT_LE(pcm.sample_rate, 192000u);
      ASSERT_FALSE(pcm.pcm.empty());
      EXPECT_EQ(pcm.pcm.size() % (pcm.channels * (pcm.bits_per_sample / 8u)), 0u);
      if (pcm.container == fo4::audio::SoundContainerKind::wav) ++wav;
      if (pcm.container == fo4::audio::SoundContainerKind::xwma) ++xwma;
    }
  }
  EXPECT_GT(wav, 0u);
  EXPECT_GT(xwma, 0u);
  EXPECT_LT(missing, seen);
}

}  // namespace test_sound_pcm_real_suite

namespace test_xwma_decoder_real_suite {

namespace {

using fo4::test::assets_common::has_suffix;

bool names_silence(const std::string& text) {
  std::string lower(text);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
  return lower.find("silence") != std::string::npos;
}

}  // namespace

TEST(XwmaDecoderRealData, ShippedXwmaDecodesCleanlyToPlausibleAudio) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto archive_path = std::filesystem::path(dir) / "Fallout4 - Sounds.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "no Fallout4 - Sounds.ba2 in FO4_DATA_DIR";
  }
  const auto archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t decoded = 0;
  for (const auto& entry : archive.entries) {
    if (!has_suffix(entry.path, ".xwm")) {
      continue;
    }
    if (decoded >= 24) {
      break;
    }
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    const auto container = fo4::audio::parse_sound_container(bytes);
    SCOPED_TRACE(entry.path);
    const auto pcm = fo4::audio::decode_xwma(bytes);
    EXPECT_EQ(pcm.bad_packets, 0u);
    EXPECT_EQ(pcm.sample_rate, container.format.sample_rate);
    EXPECT_EQ(pcm.channels, container.format.channels);
    ASSERT_FALSE(pcm.samples.empty());
    double energy = 0.0;
    std::size_t clipped = 0;
    for (const auto sample : pcm.samples) {
      energy += static_cast<double>(sample) * sample;
      clipped += (sample == 32767 || sample == -32768) ? 1u : 0u;
    }
    const double rms = std::sqrt(energy / static_cast<double>(pcm.samples.size()));
    EXPECT_LT(clipped, pcm.samples.size() / 100 + 1);
    if (names_silence(entry.path)) {
      EXPECT_LT(rms, 1.0);
    } else {
      EXPECT_GT(rms, 1.0);
    }
    EXPECT_LT(rms, 20000.0);
    ++decoded;
  }
  EXPECT_GT(decoded, 0u);
}

}  // namespace test_xwma_decoder_real_suite

namespace test_tri_file_real_suite {

namespace {

using fo4::test::assets_common::has_suffix;

}  // namespace

TEST(TriFileRealData, EveryShippedTriParsesAndTheHeadsCarryTheJawMorph) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto* shared = fo4::test::shared_meshes_archive(dir);
  if (shared == nullptr) GTEST_SKIP() << "no Fallout4 - Meshes.ba2 in FO4_DATA_DIR";
  const auto& archive = *shared;

  std::size_t parsed = 0;
  std::size_t with_jaw = 0;
  std::size_t morph_total = 0;
  for (const auto& entry : archive.entries) {
    if (!has_suffix(entry.path, ".tri")) continue;
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    fo4::nif::TriFile tri;
    ASSERT_NO_THROW(tri = fo4::nif::parse_tri(bytes)) << entry.path;
    ++parsed;
    morph_total += tri.morphs.size();
    EXPECT_EQ(tri.positions.size(), static_cast<std::size_t>(tri.vertex_count) * 3) << entry.path;
    for (const auto& morph : tri.morphs) {
      EXPECT_EQ(morph.deltas.size(), static_cast<std::size_t>(tri.vertex_count) * 3) << entry.path << " " << morph.name;
      EXPECT_FALSE(morph.name.empty()) << entry.path;
      EXPECT_TRUE(std::isfinite(morph.scale)) << entry.path << " " << morph.name;
    }
    if (tri.find("JawOpen") != nullptr) ++with_jaw;
  }
  std::cout << "tri files parsed " << parsed << " with JawOpen " << with_jaw << " morphs " << morph_total << '\n';
  EXPECT_GT(parsed, 0u);
  EXPECT_GT(with_jaw, 0u);
}

TEST(TriFileRealData, JawOpenMovesTheLowerFaceDownwardInTheEngineFrame) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const auto* shared = fo4::test::shared_meshes_archive(dir);
  if (shared == nullptr) GTEST_SKIP() << "no Fallout4 - Meshes.ba2 in FO4_DATA_DIR";
  const auto& archive = *shared;
  const auto* entry = fo4::archive::find_ba2_general_entry(archive, "Meshes\\Actors\\Character\\CharacterAssets\\BaseMaleHead.tri");
  ASSERT_NE(entry, nullptr);
  const auto tri = fo4::nif::parse_tri(fo4::archive::extract_ba2_general_entry(*entry));
  const auto* jaw = tri.find("JawOpen");
  ASSERT_NE(jaw, nullptr);
  const auto positions = fo4::nif::tri_to_engine_frame(tri.positions, 0.0f);
  const auto deltas = fo4::nif::tri_to_engine_frame(fo4::nif::tri_morph_deltas(*jaw), 0.0f);
  ASSERT_EQ(positions.size(), deltas.size());

  double moved_below = 0.0;
  double moved_above = 0.0;
  double lowest_y = 1e9;
  double highest_y = -1e9;
  for (std::size_t v = 0; v < positions.size() / 3; ++v) {
    lowest_y = std::min<double>(lowest_y, positions[v * 3 + 1]);
    highest_y = std::max<double>(highest_y, positions[v * 3 + 1]);
  }
  const double middle = (lowest_y + highest_y) * 0.5;
  for (std::size_t v = 0; v < positions.size() / 3; ++v) {
    const double dy = deltas[v * 3 + 1];
    (positions[v * 3 + 1] < middle ? moved_below : moved_above) += std::abs(dy);
  }
  std::cout << "BaseMaleHead height " << (highest_y - lowest_y) << " m, jaw motion below middle " << moved_below << " above " << moved_above << '\n';
  EXPECT_GT(highest_y - lowest_y, 0.15);
  EXPECT_LT(highest_y - lowest_y, 0.45);
  EXPECT_GT(moved_below, moved_above * 4.0);
}

}  // namespace test_tri_file_real_suite

namespace test_hcl_cloth_real_suite {

using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::uint8_t k_cloth_tail_length = 0x10;
constexpr std::size_t k_entry_stride = 5;

std::vector<std::size_t> packfile_starts(const std::vector<std::byte>& bytes) {
  static constexpr std::array<std::byte, 4> k_magic = {std::byte{0x57}, std::byte{0xE0}, std::byte{0xE0},
                                                       std::byte{0x57}};
  std::vector<std::size_t> starts;
  if (bytes.size() < 8) return starts;
  auto hit = std::search(bytes.begin() + 4, bytes.end(), k_magic.begin(), k_magic.end());
  while (hit != bytes.end()) {
    starts.push_back(static_cast<std::size_t>(hit - bytes.begin()));
    hit = std::search(hit + 4, bytes.end(), k_magic.begin(), k_magic.end());
  }
  return starts;
}

using fo4::test::assets_common::u32_at;

}

TEST(HclClothRealData, VanillaClothPackfilesRebuildByteForByteWithTheirHeaderTail) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t nifs = 0;
  std::size_t plain_headers = 0;
  std::size_t cloth = 0;
  std::size_t identical = 0;
  std::size_t collidables = 0;
  std::size_t capsules = 0;
  std::size_t tapered = 0;
  std::size_t bones = 0;
  std::size_t unexpected_headers = 0;
  std::size_t failures = 0;
  std::string first_failure;
  std::string first_mismatch;
  std::string first_unexpected;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      ++nifs;
      const auto bytes = reader.extract(i);
      for (const std::size_t m : packfile_starts(bytes)) {
        const std::size_t length = u32_at(bytes, m - 4);
        if (length < 0x50 || length > bytes.size() - m) continue;
        const std::uint16_t tail = static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[m + 0x3E]) |
                                                              (std::to_integer<std::uint8_t>(bytes[m + 0x3F]) << 8));
        if (tail == 0) {
          ++plain_headers;
          continue;
        }
        if (tail != k_cloth_tail_length) {
          ++unexpected_headers;
          if (first_unexpected.empty()) first_unexpected = path + " tail " + std::to_string(tail);
          continue;
        }
        const std::span<const std::byte> packfile(bytes.data() + m, length);
        try {
          const auto pack = fo4::nif::read_hknp_packfile(packfile);
          ++cloth;
          if (pack.header_tail.size() != tail) {
            ++failures;
            if (first_failure.empty()) first_failure = path + ": header tail length";
            continue;
          }
          const auto rebuilt = fo4::nif::write_hknp_packfile(pack);
          if (std::equal(rebuilt.begin(), rebuilt.end(), packfile.begin(), packfile.end())) {
            ++identical;
          } else if (first_mismatch.empty()) {
            first_mismatch = path + " at " + std::to_string(m);
          }
          const auto typed = fo4::nif::decode_hcl_cloth(pack);
          collidables += typed.collidables.size();
          capsules += typed.capsules.size();
          tapered += typed.tapered_capsules.size();
          bones += typed.bone_names.size();
          for (const auto& collidable : typed.collidables) {
            if (collidable.shape_object == fo4::nif::k_no_object) continue;
            const auto& shape = pack.objects[collidable.shape_object].class_name;
            if (shape != "hclCapsuleShape" && shape != "hclTaperedCapsuleShape") {
              ++failures;
              if (first_failure.empty()) first_failure = path + ": collidable shape is " + shape;
            }
          }
        } catch (const fo4::parse_error& error) {
          ++failures;
          if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
        }
      }
    }
  }

  std::cout << "nifs " << nifs << ", physics packfiles " << plain_headers << ", cloth packfiles " << cloth << ", rebuilt identical " << identical << ", collidables " << collidables << ", capsules " << capsules
            << ", tapered capsules " << tapered << ", bone names " << bones << ", unexpected headers "
            << unexpected_headers << ", failures " << failures << '\n';
  if (!first_unexpected.empty()) std::cout << "first unexpected header: " << first_unexpected << '\n';
  RecordProperty("cloth_packfile_count", std::to_string(cloth));
  RecordProperty("cloth_rebuilt_identical_count", std::to_string(identical));
  RecordProperty("physics_packfile_count", std::to_string(plain_headers));

  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_EQ(unexpected_headers, 0U) << first_unexpected;
  EXPECT_EQ(identical, cloth) << first_mismatch;
  EXPECT_GT(cloth, 0U);
}

}  // namespace test_hcl_cloth_real_suite
