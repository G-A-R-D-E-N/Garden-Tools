#include "fo4/c_api_sound.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/anim/face_emotions.hpp"
#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/lip_gestures.hpp"
#include "fo4/audio/pronunciation.hpp"
#include "fo4/audio/voice_effects.hpp"
#include "fo4/audio/voice_library.hpp"
#include "fo4/audio/weapon_sounds.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;

struct ByteOutput {
  std::vector<std::byte> bytes;
  uint8_t** out;
  size_t* size;
};

// All outputs are filled or none: a later allocation failure releases the earlier ones.
radicle_status publish_all(std::initializer_list<ByteOutput> outputs) {
  std::vector<const ByteOutput*> done;
  done.reserve(outputs.size());
  for (const auto& output : outputs) {
    const auto status = copy_out_bytes(output.bytes, output.out, output.size);
    if (status != RADICLE_STATUS_OK) {
      for (const ByteOutput* earlier : done) {
        std::free(*earlier->out);
        *earlier->out = nullptr;
        *earlier->size = 0;
      }
      return status;
    }
    done.push_back(&output);
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_audio_generate_lip_with_pronunciations(const uint8_t* wav_bytes, size_t wav_size,
                                                              const char* text_utf8, const uint8_t* dictionary,
                                                              size_t dictionary_size, uint8_t** out_lip,
                                                              size_t* out_lip_size, uint32_t* out_frame_count) {
  clear_error();
  zero_outs(out_lip, out_lip_size, out_frame_count);
  if (!wav_bytes || wav_size == 0 || !text_utf8 || (!dictionary && dictionary_size != 0) || !out_lip || !out_lip_size ||
      !out_frame_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "wav_bytes, text_utf8 and outputs are required");
  }
  return guard_exceptions("unknown exception while generating LIP", [&]() -> radicle_status {
    const auto pronunciations =
        fo4::audio::Pronunciations::read({reinterpret_cast<const char*>(dictionary), dictionary_size}, text_utf8);
    const auto generated = fo4::audio::generate_lip(as_bytes(wav_bytes, wav_size), text_utf8, &pronunciations);
    if (!generated)
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, generated.error().c_str());
    const auto status = copy_out_bytes(fo4::audio::write_lip(*generated), out_lip, out_lip_size);
    if (status != RADICLE_STATUS_OK)
      return status;
    *out_frame_count = generated->frame_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_generate_gesture_lip(const radicle_assets* assets, const uint8_t* wav_bytes,
                                                  size_t wav_size, const char* text_utf8, const uint8_t* dictionary,
                                                  size_t dictionary_size, int32_t female, uint8_t** out_lip,
                                                  size_t* out_lip_size, uint32_t* out_frame_count) {
  clear_error();
  zero_outs(out_lip, out_lip_size, out_frame_count);
  if (!assets || !wav_bytes || wav_size == 0 || !text_utf8 || (!dictionary && dictionary_size != 0) || !out_lip ||
      !out_lip_size || !out_frame_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, wav_bytes, text_utf8 and outputs are required");
  }
  return guard_exceptions("unknown exception while generating a gesture LIP", [&]() -> radicle_status {
    const auto location = assets->value.locate(fo4::anim::k_face_emotions_asset_path);
    if (!location)
      return fail(RADICLE_STATUS_NOT_FOUND, "no loose file or archive provides Misc\\FaceEmotions.bin");
    const auto states = fo4::anim::parse_face_emotions(assets->value.read(*location));
    const auto pronunciations =
        fo4::audio::Pronunciations::read({reinterpret_cast<const char*>(dictionary), dictionary_size}, text_utf8);
    const auto wav = as_bytes(wav_bytes, wav_size);
    const auto speech = fo4::audio::generate_lip(wav, text_utf8, &pronunciations);
    if (!speech)
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, speech.error().c_str());
    const auto block = fo4::audio::write_gesture_lip(*speech, states, wav, text_utf8, female != 0);
    const auto status = copy_out_bytes(block, out_lip, out_lip_size);
    if (status != RADICLE_STATUS_OK)
      return status;
    *out_frame_count = speech->frame_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_effect_catalog(uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!out_json || !out_size)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  return guard_exceptions("unknown exception while listing effects", [&] {
    return copy_out_bytes(std::string_view(fo4::audio::effect_catalog_json()), out_json, out_size);
  });
}

radicle_status radicle_audio_monitor_effects(const uint8_t* history, size_t history_size, uint32_t sample_rate,
                                             uint64_t first_frame, uint32_t block_frames, const char* chain_json,
                                             uint8_t** out_pcm, size_t* out_size) {
  clear_error();
  zero_outs(out_pcm, out_size);
  if ((!history && history_size != 0) || !chain_json || !out_pcm || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history, chain_json and outputs are required");
  }
  return guard_exceptions("unknown exception while monitoring effects", [&] {
    const auto chain = fo4::audio::parse_effect_chain(chain_json);
    const auto block = fo4::audio::monitor_effect_chain(as_bytes(history, history_size), sample_rate, first_frame,
                                                        block_frames, chain);
    return copy_out_bytes(block, out_pcm, out_size);
  });
}

radicle_status radicle_audio_apply_effects(const uint8_t* sound_bytes, size_t sound_size, const char* chain_json,
                                           uint8_t** out_wav, size_t* out_size) {
  clear_error();
  zero_outs(out_wav, out_size);
  if (!sound_bytes || sound_size == 0 || !chain_json || !out_wav || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "sound_bytes, chain_json and outputs are required");
  }
  return guard_exceptions("unknown exception while applying effects", [&] {
    const auto chain = fo4::audio::parse_effect_chain(chain_json);
    auto buffer = fo4::audio::decode_audio_buffer(as_bytes(sound_bytes, sound_size));
    fo4::audio::apply_effect_chain(buffer, chain);
    return copy_out_bytes(fo4::audio::encode_audio_buffer(buffer), out_wav, out_size);
  });
}

radicle_status radicle_audio_generate_gun_fire(const uint8_t* shot_bytes, size_t shot_size, const char* params_json,
                                               uint8_t** out_loop, size_t* out_loop_size, uint8_t** out_tail,
                                               size_t* out_tail_size) {
  clear_error();
  zero_outs(out_loop, out_loop_size, out_tail, out_tail_size);
  if (!shot_bytes || shot_size == 0 || !params_json || !out_loop || !out_loop_size || !out_tail || !out_tail_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "shot_bytes, params_json and outputs are required");
  }
  return guard_exceptions("unknown exception while generating gun fire", [&] {
    const auto params = fo4::audio::parse_gun_fire_params(params_json);
    const auto shot = fo4::audio::decode_audio_buffer(as_bytes(shot_bytes, shot_size));
    const auto sounds = fo4::audio::generate_gun_fire(shot, params);
    return publish_all({{fo4::audio::encode_audio_buffer(sounds.loop), out_loop, out_loop_size},
                        {fo4::audio::encode_audio_buffer(sounds.tail), out_tail, out_tail_size}});
  });
}

radicle_status radicle_audio_generate_laser(const uint8_t* source_bytes, size_t source_size, const char* params_json,
                                            uint8_t** out_start, size_t* out_start_size, uint8_t** out_loop,
                                            size_t* out_loop_size, uint8_t** out_end, size_t* out_end_size) {
  clear_error();
  zero_outs(out_start, out_start_size, out_loop, out_loop_size, out_end, out_end_size);
  if (!source_bytes || source_size == 0 || !params_json || !out_start || !out_start_size || !out_loop ||
      !out_loop_size || !out_end || !out_end_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source_bytes, params_json and outputs are required");
  }
  return guard_exceptions("unknown exception while generating laser sounds", [&] {
    const auto params = fo4::audio::parse_laser_params(params_json);
    const auto source = fo4::audio::decode_audio_buffer(as_bytes(source_bytes, source_size));
    const auto sounds = fo4::audio::generate_laser(source, params);
    return publish_all({{fo4::audio::encode_audio_buffer(sounds.start), out_start, out_start_size},
                        {fo4::audio::encode_audio_buffer(sounds.loop), out_loop, out_loop_size},
                        {fo4::audio::encode_audio_buffer(sounds.end), out_end, out_end_size}});
  });
}

radicle_status radicle_audio_list_voice_files(const radicle_assets* assets, const char* query_json,
                                              const char* lines_json, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!assets || !query_json || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, query_json and outputs are required");
  }
  return guard_exceptions("unknown exception while listing voice files", [&] {
    const auto lines = lines_json == nullptr ? std::string_view() : std::string_view(lines_json);
    return copy_out_bytes(std::string_view(fo4::audio::list_voice_files_json(assets->value, query_json, lines)),
                          out_json, out_size);
  });
}

}  // extern "C"
