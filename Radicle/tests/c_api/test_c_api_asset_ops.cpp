#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_archive_ops.h"
#include "fo4/c_api_material_file.h"
#include "fo4/c_api_sound.h"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/material/material_ops.hpp"
#include "fo4/texture/dds.hpp"
#include "material_file_builder.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace {

std::string take_string(uint8_t* bytes, size_t size) {
  std::string out;
  if (bytes && size != 0) {
    out.assign(reinterpret_cast<const char*>(bytes), size);
  }
  radicle_free_bytes(bytes);
  return out;
}

std::vector<std::byte> make_minimal_pcm_wav() {
  fo4::audio::SoundPcm pcm;
  pcm.sample_rate = 16000;
  pcm.channels = 1;
  pcm.bits_per_sample = 16;
  pcm.pcm.resize(1600 * 2, std::byte{0x10});
  return fo4::audio::encode_wav(pcm);
}

std::vector<std::byte> gloss_ramp_dds() {
  fo4::texture::DdsInfo info{};
  info.width = 8;
  info.height = 8;
  info.mip_count = 1;
  info.array_size = 1;
  info.depth = 1;
  info.format = *fo4::texture::lookup_format(28);
  auto file = fo4::texture::build_dds_header(info);
  for (int i = 0; i < 64; ++i) {
    file.insert(file.end(), {std::uint8_t{255}, static_cast<std::uint8_t>(i * 4), std::uint8_t{0}, std::uint8_t{255}});
  }
  const auto view = std::as_bytes(std::span(file));
  return {view.begin(), view.end()};
}

nlohmann::json upgrade_call(const nlohmann::json& request, radicle_status expected) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_asset_pbr_upgrade(request.dump().c_str(), &bytes, &size), expected) << radicle_last_error();
  const auto text = take_string(bytes, size);
  return text.empty() ? nlohmann::json::object() : nlohmann::json::parse(text);
}

}  // namespace

TEST(CApiAssetOps, MaterialJsonAndApplyFieldRoundTrip) {
  const auto bgsm = fo4::test::material_bgsm({.version = 2});
  radicle_material_file* file = nullptr;
  ASSERT_EQ(radicle_material_file_read(reinterpret_cast<const uint8_t*>(bgsm.data()), bgsm.size(), &file),
            RADICLE_STATUS_OK)
      << radicle_last_error();

  ASSERT_EQ(radicle_material_file_apply_field(file, "TileU", "false"), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_material_file_apply_field(file, "Ssr", "true"), RADICLE_STATUS_OK) << radicle_last_error();

  uint8_t* json_bytes = nullptr;
  size_t json_size = 0;
  ASSERT_EQ(radicle_material_file_to_json(file, &json_bytes, &json_size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto json_text = take_string(json_bytes, json_size);
  EXPECT_FALSE(json_text.empty());

  radicle_material_file* parsed = nullptr;
  ASSERT_EQ(radicle_material_file_from_json(reinterpret_cast<const uint8_t*>(json_text.data()), json_text.size(), &parsed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(parsed, nullptr);

  uint8_t ssr = 0;
  ASSERT_EQ(radicle_material_file_get_bool(parsed, "ScreenSpaceReflections", &ssr), RADICLE_STATUS_OK);
  EXPECT_EQ(ssr, 1u);

  radicle_material_file_destroy(parsed);
  radicle_material_file_destroy(file);
}

TEST(CApiAssetOps, PbrUpgradePlansThenWritesTheMaterialAndItsTextures) {
  fo4::test::TempDir temp("radicle_pbr_upgrade");
  const auto data = temp.path / "Data";
  const auto out = temp.path / "Out";
  std::filesystem::create_directories(data / "materials" / "props");
  std::filesystem::create_directories(data / "textures" / "props");

  auto material = fo4::material::read_material_file(fo4::test::material_bgsm({.version = 2, .trailing = false}));
  ASSERT_TRUE(fo4::material::set_text(material, "SmoothSpecTexture", "props\\rust_s.dds"));
  const auto material_path = data / "materials" / "props" / "rust.bgsm";
  fo4::io::write_file_atomic(material_path, fo4::material::write_material_file(material));
  fo4::io::write_file_atomic(data / "textures" / "props" / "rust_s.dds", gloss_ramp_dds());

  nlohmann::json request{{"inputs", nlohmann::json::array({fo4::io::utf8(material_path)})},
                         {"output", fo4::io::utf8(out)},
                         {"dryRun", true}};
  const auto plan = upgrade_call(request, RADICLE_STATUS_OK);
  EXPECT_EQ(plan["ready"].get<int>(), 1) << plan.dump();
  EXPECT_EQ(plan["failed"].get<int>(), 0) << plan.dump();
  EXPECT_FALSE(std::filesystem::exists(out));

  request["dryRun"] = false;
  const auto applied = upgrade_call(request, RADICLE_STATUS_OK);
  ASSERT_EQ(applied["upgraded"].get<int>(), 1) << applied.dump();
  const auto upgraded =
      fo4::material::read_material_file(fo4::io::read_file_bytes(out / "materials" / "props" / "rust.bgsm"));
  EXPECT_EQ(upgraded.version(), 22u);
  const auto lighting = fo4::material::get_field<std::string>(upgraded, "LightingTexture");
  ASSERT_TRUE(lighting.has_value());
  EXPECT_EQ(fo4::material::text(*lighting), "props\\rust_l.dds");
  EXPECT_TRUE(std::filesystem::exists(out / "textures" / "pbrupgrade" / "dielectric_r.dds"));
  const auto dds = fo4::io::read_file_bytes(out / "textures" / "props" / "rust_l.dds");
  const auto info =
      fo4::texture::read_dds({reinterpret_cast<const std::uint8_t*>(dds.data()), dds.size()});
  EXPECT_EQ(info.dxgi_format(), 71);
  EXPECT_EQ(info.width, 8);

  const auto again = upgrade_call(request, RADICLE_STATUS_OK);
  EXPECT_EQ(again["failed"].get<int>(), 1) << again.dump();

  request["output"] = fo4::io::utf8(data);
  upgrade_call(request, RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiAssetOps, MaterialApplyConditionalFields) {
  auto file = fo4::material::read_material_file(fo4::test::material_bgsm({.version = 2}));
  const std::map<std::string, std::string, std::less<>> changes{
      {"EmitEnabled", "true"},
      {"EmittanceColor", "1.0, 0.5, 0.25"},
  };
  const auto applied = fo4::material::apply_material_fields(file, changes);
  ASSERT_TRUE(applied.has_value()) << applied.error().message;
  EXPECT_EQ(applied->size(), 2u);
}

TEST(CApiAssetOps, AudioWavFuzAndLipCApi) {
  const auto wav = make_minimal_pcm_wav();
  int32_t is_pcm = 0;
  ASSERT_EQ(radicle_audio_is_pcm_wav(reinterpret_cast<const uint8_t*>(wav.data()), wav.size(), &is_pcm),
            RADICLE_STATUS_OK);
  EXPECT_EQ(is_pcm, 1);

  const uint8_t lip_in[] = {'L', 'I', 'P', '1'};
  const uint8_t xwm_in[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0};
  uint8_t* fuz_bytes = nullptr;
  size_t fuz_size = 0;
  ASSERT_EQ(radicle_audio_pack_fuz(lip_in, sizeof(lip_in), xwm_in, sizeof(xwm_in), &fuz_bytes, &fuz_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(fuz_bytes, nullptr);

  uint8_t* lip_out = nullptr;
  size_t lip_out_size = 0;
  uint8_t* xwm_out = nullptr;
  size_t xwm_out_size = 0;
  ASSERT_EQ(radicle_audio_unpack_fuz(fuz_bytes, fuz_size, &lip_out, &lip_out_size, &xwm_out, &xwm_out_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(lip_out_size, sizeof(lip_in));
  EXPECT_EQ(xwm_out_size, sizeof(xwm_in));
  radicle_free_bytes(lip_out);
  radicle_free_bytes(xwm_out);
  radicle_free_bytes(fuz_bytes);

  uint8_t* generated_lip = nullptr;
  size_t generated_lip_size = 0;
  uint32_t frame_count = 0;
  ASSERT_EQ(radicle_audio_generate_lip(reinterpret_cast<const uint8_t*>(wav.data()), wav.size(), "hello world",
                                       &generated_lip, &generated_lip_size, &frame_count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_GT(generated_lip_size, 0u);
  EXPECT_GT(frame_count, 0u);
  radicle_free_bytes(generated_lip);

  EXPECT_TRUE(fo4::audio::is_supported_audio_extension(".WAV"));
  EXPECT_FALSE(fo4::audio::is_supported_audio_extension(".txt"));
  const auto ext = fo4::audio::normalize_audio_extension(".MP3");
  ASSERT_TRUE(ext.has_value());
  EXPECT_EQ(*ext, "mp3");
}

TEST(CApiAssetOps, DialogueLipLengthComesFromTheRequestThenTheWavThenTheText) {
  const auto wav = make_minimal_pcm_wav();
  const std::string text(28, 'a');
  struct Case {
    double requested;
    size_t wav_size;
    double seconds;
    int32_t source;
  };
  for (const auto& c : {Case{2.0, wav.size(), 2.0, 0}, Case{0.0, wav.size(), 0.1, 1}, Case{0.0, 0, 2.0, 2}}) {
    uint8_t* lip = nullptr;
    size_t lip_size = 0;
    uint32_t frames = 0;
    double seconds = 0.0;
    int32_t source = -1;
    ASSERT_EQ(radicle_audio_generate_dialogue_lip(text.c_str(), c.requested,
                                                  c.wav_size ? reinterpret_cast<const uint8_t*>(wav.data()) : nullptr,
                                                  c.wav_size, &lip, &lip_size, &frames, &seconds, &source),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    EXPECT_NEAR(seconds, c.seconds, 1e-6);
    EXPECT_EQ(source, c.source);
    EXPECT_GT(lip_size, 0u);
    EXPECT_GT(frames, 0u);
    radicle_free_bytes(lip);
  }
}

TEST(CApiAssetOps, ArchiveSanitizeExtractAndRewriteVersion) {
  uint8_t* sanitized = nullptr;
  size_t sanitized_size = 0;
  ASSERT_EQ(radicle_ba2_sanitize_relative_path("/meshes/test/a.nif/", &sanitized, &sanitized_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_string(sanitized, sanitized_size), "meshes\\test\\a.nif");

  fo4::test::TempDir temp("radicle_asset_ops");
  const auto src_ba2 = temp.path / "source.ba2";
  const auto out_ba2 = temp.path / "rewritten.ba2";
  const auto extracted = temp.path / "hello.txt";

  fo4::archive::Ba2Packer packer(fo4::archive::Ba2PackOptions{.kind = fo4::archive::Ba2Kind::general, .version = 1});
  const std::string payload = "hello radicle";
  packer.add("scripts\\hello.txt", std::as_bytes(std::span<const char>(payload.data(), payload.size())));
  const auto parts = packer.finish();
  ASSERT_EQ(parts.size(), 1u);
  fo4::io::write_file_atomic(src_ba2, parts[0].bytes);

  ASSERT_EQ(radicle_ba2_extract_file(src_ba2.string().c_str(), "scripts\\hello.txt", extracted.string().c_str(), 1),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(fo4::io::read_file_text(extracted), payload);

  uint32_t from_version = 0;
  size_t entry_count = 0;
  size_t bytes_written = 0;
  ASSERT_EQ(radicle_ba2_rewrite_version(src_ba2.string().c_str(), out_ba2.string().c_str(), 8, 1,
                                        &from_version, &entry_count, &bytes_written),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(from_version, 1u);
  EXPECT_EQ(entry_count, 1u);
  EXPECT_GT(bytes_written, 0u);

  const auto cmp = fo4::archive::compare_ba2_archives(src_ba2, out_ba2);
  EXPECT_TRUE(cmp.added.empty());
  EXPECT_TRUE(cmp.removed.empty());
  EXPECT_TRUE(cmp.changed.empty());
  EXPECT_EQ(cmp.identical_count, 1u);
}
