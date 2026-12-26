#include "fo4/c_api_sound.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/anim/face_emotions.hpp"
#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/pronunciation.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/audio/voice_path.hpp"
#include "fo4/audio/xwma_decoder.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;

struct FaceEmotionsHolder {
  radicle_face_emotions view{};
  fo4::anim::FaceEmotions data;
  std::vector<const char*> names;
};

radicle_status publish_face_emotions(fo4::anim::FaceEmotions data, radicle_face_emotions** out_emotions) {
  auto holder = std::make_unique<FaceEmotionsHolder>();
  holder->data = std::move(data);
  for (const auto& name : holder->data.names) holder->names.push_back(name.c_str());
  holder->view.row_count = holder->data.names.size();
  holder->view.slot_count = fo4::anim::k_face_emotions_slot_count;
  holder->view.names = data_or_null(holder->names);
  holder->view.weights = data_or_null(holder->data.weights);
  return finish_holder(std::move(holder), out_emotions);
}

radicle_status fill_sound(const fo4::audio::SoundPcm& sound, uint8_t** out_pcm, size_t* out_pcm_size,
                          uint32_t* out_sample_rate, uint16_t* out_channels, uint16_t* out_bits_per_sample,
                          int32_t* out_container, size_t* out_bad_packets) {
  if (!sound.pcm.empty()) {
    auto* buffer = static_cast<uint8_t*>(std::malloc(sound.pcm.size()));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the decoded samples");
    std::memcpy(buffer, sound.pcm.data(), sound.pcm.size());
    *out_pcm = buffer;
  }
  *out_pcm_size = sound.pcm.size();
  *out_sample_rate = sound.sample_rate;
  *out_channels = sound.channels;
  *out_bits_per_sample = sound.bits_per_sample;
  *out_container = static_cast<int32_t>(sound.container);
  *out_bad_packets = sound.bad_packets;
  return RADICLE_STATUS_OK;
}

}

extern "C" {

radicle_status radicle_audio_decode_sound(const uint8_t* bytes,
                                          size_t size,
                                          uint8_t** out_pcm,
                                          size_t* out_pcm_size,
                                          uint32_t* out_sample_rate,
                                          uint16_t* out_channels,
                                          uint16_t* out_bits_per_sample,
                                          int32_t* out_container,
                                          size_t* out_bad_packets) {
  clear_error();
  if (out_pcm) *out_pcm = nullptr;
  if (out_pcm_size) *out_pcm_size = 0;
  if (out_sample_rate) *out_sample_rate = 0;
  if (out_channels) *out_channels = 0;
  if (out_bits_per_sample) *out_bits_per_sample = 0;
  if (out_container) *out_container = 0;
  if (out_bad_packets) *out_bad_packets = 0;
  if (!bytes || size == 0 || !out_pcm || !out_pcm_size || !out_sample_rate || !out_channels ||
      !out_bits_per_sample || !out_container || !out_bad_packets) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception while decoding a sound", [&] {
    return fill_sound(fo4::audio::decode_sound(as_bytes(bytes, size)), out_pcm, out_pcm_size, out_sample_rate,
                      out_channels, out_bits_per_sample, out_container, out_bad_packets);
  });
}

radicle_status radicle_audio_pcm_to_wav(const uint8_t* pcm,
                                        size_t pcm_size,
                                        uint32_t sample_rate,
                                        uint16_t channels,
                                        uint16_t bits_per_sample,
                                        uint8_t** out_wav,
                                        size_t* out_wav_size) {
  clear_error();
  if (out_wav) *out_wav = nullptr;
  if (out_wav_size) *out_wav_size = 0;
  if (!out_wav || !out_wav_size || (!pcm && pcm_size != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "pcm, out_wav and out_wav_size are required");
  }
  const uint32_t block_align = uint32_t{channels} * (bits_per_sample / 8u);
  if (sample_rate == 0 || channels == 0 || (bits_per_sample != 8 && bits_per_sample != 16) ||
      block_align > 0xFFFFu || uint64_t{sample_rate} * block_align > 0xFFFFFFFFu) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "WAV needs 8 or 16 bit samples, a channel count and a sample rate whose header fields fit");
  }
  return guard_exceptions("unknown exception while encoding a WAV", [&] {
    fo4::audio::SoundPcm sound;
    sound.sample_rate = sample_rate;
    sound.channels = channels;
    sound.bits_per_sample = bits_per_sample;
    const auto samples = as_bytes(pcm, pcm_size);
    sound.pcm.assign(samples.begin(), samples.end());
    return copy_out_bytes(fo4::audio::encode_wav(sound), out_wav, out_wav_size,
                          CopyMessages{"out_wav and out_wav_size are required", "failed to allocate the WAV"});
  });
}

radicle_status radicle_audio_decode_chunk(const uint8_t* bytes,
                                          size_t size,
                                          double start_seconds,
                                          double length_seconds,
                                          radicle_audio_chunk* out_chunk) {
  clear_error();
  if (out_chunk) *out_chunk = {};
  if (!bytes || size == 0 || !out_chunk) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_chunk are required");
  }
  return guard_exceptions("unknown exception while decoding a sound chunk", [&] {
    const auto chunk = fo4::audio::decode_sound_chunk(as_bytes(bytes, size), start_seconds, length_seconds);
    const auto status = copy_out_bytes(chunk.wav, &out_chunk->wav, &out_chunk->wav_size,
                                       CopyMessages{"out_chunk is required", "failed to allocate the WAV"});
    if (status != RADICLE_STATUS_OK) return status;
    out_chunk->start_seconds = chunk.start_seconds;
    out_chunk->seconds = chunk.seconds;
    out_chunk->total_seconds = chunk.total_seconds;
    out_chunk->end_of_stream = chunk.end_of_stream ? 1 : 0;
    out_chunk->sample_rate = chunk.sample_rate;
    out_chunk->channels = chunk.channels;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_assets_read_sound(const radicle_assets* assets,
                                         const char* name,
                                         uint8_t** out_path,
                                         size_t* out_path_size,
                                         uint8_t** out_pcm,
                                         size_t* out_pcm_size,
                                         uint32_t* out_sample_rate,
                                         uint16_t* out_channels,
                                         uint16_t* out_bits_per_sample,
                                         int32_t* out_container,
                                         size_t* out_bad_packets) {
  clear_error();
  if (out_path) *out_path = nullptr;
  if (out_path_size) *out_path_size = 0;
  if (out_pcm) *out_pcm = nullptr;
  if (out_pcm_size) *out_pcm_size = 0;
  if (out_sample_rate) *out_sample_rate = 0;
  if (out_channels) *out_channels = 0;
  if (out_bits_per_sample) *out_bits_per_sample = 0;
  if (out_container) *out_container = 0;
  if (out_bad_packets) *out_bad_packets = 0;
  if (!assets || !name || !out_path || !out_path_size || !out_pcm || !out_pcm_size || !out_sample_rate ||
      !out_channels || !out_bits_per_sample || !out_container || !out_bad_packets) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, name and every output are required");
  }
  return guard_exceptions("unknown exception while reading a sound asset", [&] {
    const auto sound = fo4::audio::read_sound(assets->value, name);
    if (!sound) return fail(RADICLE_STATUS_NOT_FOUND, "no loose file or archive provides this sound");
    auto* path = static_cast<uint8_t*>(std::malloc(sound->path.size() + 1));
    if (!path) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the sound path");
    std::memcpy(path, sound->path.data(), sound->path.size());
    path[sound->path.size()] = 0;
    const auto status = fill_sound(sound->pcm, out_pcm, out_pcm_size, out_sample_rate, out_channels,
                                   out_bits_per_sample, out_container, out_bad_packets);
    if (status != RADICLE_STATUS_OK) {
      std::free(path);
      return status;
    }
    *out_path = path;
    *out_path_size = sound->path.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_decode_xwma(const uint8_t* bytes,
                                         size_t size,
                                         uint8_t** out_pcm,
                                         size_t* out_pcm_size,
                                         uint32_t* out_sample_rate,
                                         uint16_t* out_channels,
                                         size_t* out_bad_packets) {
  clear_error();
  if (out_pcm) *out_pcm = nullptr;
  if (out_pcm_size) *out_pcm_size = 0;
  if (out_sample_rate) *out_sample_rate = 0;
  if (out_channels) *out_channels = 0;
  if (out_bad_packets) *out_bad_packets = 0;
  if (!bytes || size == 0 || !out_pcm || !out_pcm_size || !out_sample_rate || !out_channels || !out_bad_packets) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception while decoding xWMA", [&] {
    const auto pcm = fo4::audio::decode_xwma(std::as_bytes(std::span<const uint8_t>(bytes, size)));
    const size_t byte_count = pcm.samples.size() * sizeof(int16_t);
    if (byte_count != 0) {
      auto* buffer = static_cast<uint8_t*>(std::malloc(byte_count));
      if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the decoded samples");
      std::memcpy(buffer, pcm.samples.data(), byte_count);
      *out_pcm = buffer;
    }
    *out_pcm_size = byte_count;
    *out_sample_rate = pcm.sample_rate;
    *out_channels = pcm.channels;
    *out_bad_packets = pcm.bad_packets;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_decode_lip(const uint8_t* bytes,
                                        size_t size,
                                        uint32_t* out_frame_count,
                                        int32_t* out_preroll_frames,
                                        uint32_t* out_phoneme_count,
                                        uint32_t* out_modifier_count,
                                        float** out_weights,
                                        size_t* out_weight_count) {
  clear_error();
  if (out_frame_count) *out_frame_count = 0;
  if (out_preroll_frames) *out_preroll_frames = 0;
  if (out_phoneme_count) *out_phoneme_count = 0;
  if (out_modifier_count) *out_modifier_count = 0;
  if (out_weights) *out_weights = nullptr;
  if (out_weight_count) *out_weight_count = 0;
  if (!bytes || size == 0 || !out_frame_count || !out_preroll_frames || !out_phoneme_count || !out_modifier_count ||
      !out_weights || !out_weight_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception while decoding a lip block", [&] {
    const auto lip = fo4::audio::parse_lip(as_bytes(bytes, size));
    const size_t byte_count = lip.weights.size() * sizeof(float);
    auto* buffer = static_cast<float*>(std::malloc(byte_count));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the lip weights");
    std::memcpy(buffer, lip.weights.data(), byte_count);
    *out_weights = buffer;
    *out_weight_count = lip.weights.size();
    *out_frame_count = lip.frame_count;
    *out_preroll_frames = lip.preroll_frames;
    *out_phoneme_count = lip.phoneme_count;
    *out_modifier_count = lip.modifier_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_decode_face_lip(const uint8_t* bytes,
                                             size_t size,
                                             uint32_t* out_frame_count,
                                             uint32_t* out_morph_count,
                                             float** out_weights,
                                             size_t* out_weight_count) {
  clear_error();
  if (out_frame_count) *out_frame_count = 0;
  if (out_morph_count) *out_morph_count = 0;
  if (out_weights) *out_weights = nullptr;
  if (out_weight_count) *out_weight_count = 0;
  if (!bytes || size == 0 || !out_frame_count || !out_morph_count || !out_weights || !out_weight_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception while decoding a TOM3 lip block", [&] {
    const auto span = as_bytes(bytes, size);
    if (!fo4::audio::is_face_lip(span)) return RADICLE_STATUS_OK;
    const auto lip = fo4::audio::parse_face_lip(span);
    const size_t byte_count = lip.weights.size() * sizeof(float);
    auto* buffer = static_cast<float*>(std::malloc(byte_count));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the lip weights");
    std::memcpy(buffer, lip.weights.data(), byte_count);
    *out_weights = buffer;
    *out_weight_count = lip.weights.size();
    *out_frame_count = lip.frame_count;
    *out_morph_count = fo4::audio::k_lip_face_morph_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_format_voice_path(const char* plugin,
                                               const char* voice_type,
                                               uint32_t info_form_id,
                                               uint32_t response_index,
                                               const char* language,
                                               const char* variant,
                                               const char* extension,
                                               uint8_t** out_path,
                                               size_t* out_size) {
  clear_error();
  if (out_path) *out_path = nullptr;
  if (out_size) *out_size = 0;
  if (!plugin || !voice_type || !out_path || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, voice_type and both outputs are required");
  }
  return guard_exceptions("unknown exception while formatting a voice path", [&] {
    const std::string_view ext = (extension && *extension) ? std::string_view{extension} : std::string_view{"fuz"};
    const auto path = fo4::audio::format_voice_path(plugin, voice_type, info_form_id, response_index,
                                                    language ? std::string_view{language} : std::string_view{},
                                                    variant ? std::string_view{variant} : std::string_view{}, ext);
    auto* buffer = static_cast<uint8_t*>(std::malloc(path.size()));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the voice path");
    std::memcpy(buffer, path.data(), path.size());
    *out_path = buffer;
    *out_size = path.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lip_phoneme_name(uint32_t slot, const char** out_name) {
  clear_error();
  if (out_name) *out_name = nullptr;
  if (!out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_name is required");
  return guard_exceptions("unknown exception while naming a lip phoneme", [&] {
    *out_name = fo4::audio::lip_phoneme_name(slot).data();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lip_face_morph_name(uint32_t slot, const char** out_name) {
  clear_error();
  if (out_name) *out_name = nullptr;
  if (!out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_name is required");
  return guard_exceptions("unknown exception while naming a lip face morph", [&] {
    *out_name = fo4::audio::lip_face_morph_name(slot).data();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lip_slot_morph_count(uint32_t slot, size_t* out_count) {
  clear_error();
  if (out_count) *out_count = 0;
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  return guard_exceptions("unknown exception while counting lip slot morphs", [&] {
    *out_count = fo4::audio::lip_slot_morphs(slot).size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lip_slot_morph(uint32_t slot, size_t index, const char** out_morph, float* out_weight) {
  clear_error();
  if (out_morph) *out_morph = nullptr;
  if (out_weight) *out_weight = 0.0f;
  if (!out_morph || !out_weight) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_morph and out_weight are required");
  return guard_exceptions("unknown exception while reading a lip slot morph", [&] {
    const auto morphs = fo4::audio::lip_slot_morphs(slot);
    if (index >= morphs.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lip slot morph index is out of range");
    *out_morph = morphs[index].morph.data();
    *out_weight = morphs[index].weight;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_generate_dialogue_lip(const char* text_utf8, double seconds, const uint8_t* wav_bytes,
                                                   size_t wav_size, uint8_t** out_lip, size_t* out_lip_size,
                                                   uint32_t* out_frame_count, double* out_seconds,
                                                   int32_t* out_source) {
  return guard_exceptions("unknown exception while generating a dialogue LIP", [&] {
    return radicle_audio_generate_dialogue_lip_with_pronunciations(text_utf8, seconds, wav_bytes, wav_size, nullptr, 0,
                                                                   out_lip, out_lip_size, out_frame_count, out_seconds,
                                                                   out_source);
  });
}

radicle_status radicle_audio_generate_dialogue_lip_with_pronunciations(
    const char* text_utf8, double seconds, const uint8_t* wav_bytes, size_t wav_size, const uint8_t* dictionary,
    size_t dictionary_size, uint8_t** out_lip, size_t* out_lip_size, uint32_t* out_frame_count, double* out_seconds,
    int32_t* out_source) {
  clear_error();
  zero_outs(out_lip, out_lip_size, out_frame_count, out_seconds, out_source);
  if (!text_utf8 || (!wav_bytes && wav_size != 0) || (!dictionary && dictionary_size != 0) || !out_lip ||
      !out_lip_size || !out_frame_count || !out_seconds || !out_source) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text_utf8 and outputs are required");
  }
  return guard_exceptions("unknown exception while generating a dialogue LIP", [&]() -> radicle_status {
    const std::string_view text{text_utf8};
    double length = seconds;
    int32_t source = 0;
    if (!(length > 0.0) && wav_size != 0) {
      length = fo4::audio::wav_duration_seconds(as_bytes(wav_bytes, wav_size));
      source = 1;
    }
    if (!(length > 0.0)) {
      length = std::max(1.0, static_cast<double>(text.size()) / 14.0);
      source = 2;
    }
    const auto pronunciations = fo4::audio::Pronunciations::read(
        {reinterpret_cast<const char*>(dictionary), dictionary_size}, text);
    const auto lip = fo4::audio::generate_lip(text, length, &pronunciations);
    const auto status = copy_out_bytes(fo4::audio::encode_lip(lip), out_lip, out_lip_size,
                                       CopyMessages{"out_lip and out_lip_size are required",
                                                    "failed to allocate LIP bytes"});
    if (status != RADICLE_STATUS_OK) return status;
    *out_frame_count = lip.frame_count;
    *out_seconds = length;
    *out_source = source;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_face_emotions_decode(const uint8_t* bytes, size_t size, radicle_face_emotions** out_emotions) {
  clear_error();
  if (out_emotions) *out_emotions = nullptr;
  if (!bytes || size == 0 || !out_emotions) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_emotions are required");
  return guard_exceptions("unknown exception while decoding face emotions", [&] {
    return publish_face_emotions(fo4::anim::parse_face_emotions(as_bytes(bytes, size)), out_emotions);
  });
}

radicle_status radicle_face_emotions_read(const radicle_assets* assets, radicle_face_emotions** out_emotions) {
  clear_error();
  if (out_emotions) *out_emotions = nullptr;
  if (!assets || !out_emotions) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets and out_emotions are required");
  return guard_exceptions("unknown exception while reading face emotions", [&] {
    const auto location = assets->value.locate(fo4::anim::k_face_emotions_asset_path);
    if (!location) return fail(RADICLE_STATUS_NOT_FOUND, "no loose file or archive provides Misc\\FaceEmotions.bin");
    return publish_face_emotions(fo4::anim::parse_face_emotions(assets->value.read(*location)), out_emotions);
  });
}

void radicle_face_emotions_free(radicle_face_emotions* emotions) {
  clear_error();
  free_holder<FaceEmotionsHolder>(emotions);
}

}
