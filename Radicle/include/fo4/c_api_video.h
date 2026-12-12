#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_bk2_container radicle_bk2_container;
typedef struct radicle_bk2_decoder radicle_bk2_decoder;

typedef struct radicle_bk2_info {
  uint8_t signature[4];
  uint32_t file_size;
  uint32_t frame_count;
  uint32_t max_frame_size;
  uint32_t width;
  uint32_t height;
  uint32_t fps_num;
  uint32_t fps_den;
  uint32_t flags;
  uint32_t data_offset;
  uint32_t audio_track_count;
  int32_t has_alpha;
} radicle_bk2_info;

typedef struct radicle_bk2_audio_track {
  uint32_t track_id;
  uint32_t max_decoded_size;
  uint16_t sample_rate;
  uint16_t flags;
  uint16_t channels;
  uint16_t uses_dct;
} radicle_bk2_audio_track;

typedef struct radicle_bk2_frame_entry {
  uint32_t offset;
  uint32_t size;
  int32_t is_keyframe;
} radicle_bk2_frame_entry;

typedef struct radicle_bk2_decoder_info {
  uint32_t width;
  uint32_t height;
  uint32_t frame_count;
  uint32_t current_frame;
  uint32_t fps_num;
  uint32_t fps_den;
  int32_t has_alpha;
  uint32_t audio_track_count;
  int32_t active_audio_track;
  uint32_t audio_sample_rate;
  uint16_t audio_channels;
  uint16_t audio_bits_per_sample;
  uint32_t audio_max_packet_size;
} radicle_bk2_decoder_info;

RADICLE_API radicle_status radicle_bk2_read_info(const uint8_t* bytes,
                                                 size_t size,
                                                 radicle_bk2_info* out_info);

RADICLE_API radicle_status radicle_bk2_read_file_info(const char* path,
                                                      radicle_bk2_info* out_info);

RADICLE_API radicle_status radicle_bk2_container_open(const uint8_t* bytes,
                                                      size_t size,
                                                      radicle_bk2_container** out_container);

RADICLE_API radicle_status radicle_bk2_container_open_file(const char* path,
                                                           radicle_bk2_container** out_container);

RADICLE_API void radicle_bk2_container_destroy(radicle_bk2_container* container);

RADICLE_API radicle_status radicle_bk2_container_get_info(const radicle_bk2_container* container,
                                                          radicle_bk2_info* out_info);

/* Caller must release *out_tracks with radicle_free_bk2_audio_tracks. */
RADICLE_API radicle_status radicle_bk2_container_audio_tracks(const radicle_bk2_container* container,
                                                              radicle_bk2_audio_track** out_tracks,
                                                              size_t* out_count);

RADICLE_API void radicle_free_bk2_audio_tracks(radicle_bk2_audio_track* tracks);

/* Caller must release *out_frames with radicle_free_bk2_frames. */
RADICLE_API radicle_status radicle_bk2_container_frames(const radicle_bk2_container* container,
                                                        radicle_bk2_frame_entry** out_frames,
                                                        size_t* out_count);

RADICLE_API void radicle_free_bk2_frames(radicle_bk2_frame_entry* frames);

RADICLE_API radicle_status radicle_bk2_runtime_available(const char* library_path,
                                                         int32_t* out_available);

RADICLE_API radicle_status radicle_bk2_decoder_open_file(const char* path,
                                                         const char* library_path,
                                                         int32_t audio_track_index,
                                                         radicle_bk2_decoder** out_decoder);

RADICLE_API radicle_status radicle_bk2_decoder_open_memory(const uint8_t* bytes,
                                                           size_t size,
                                                           const char* library_path,
                                                           int32_t audio_track_index,
                                                           radicle_bk2_decoder** out_decoder);

RADICLE_API radicle_status radicle_bk2_decoder_open_file_native(const char* path,
                                                                int32_t audio_track_index,
                                                                radicle_bk2_decoder** out_decoder);

RADICLE_API radicle_status radicle_bk2_decoder_open_memory_native(const uint8_t* bytes,
                                                                  size_t size,
                                                                  int32_t audio_track_index,
                                                                  radicle_bk2_decoder** out_decoder);

RADICLE_API void radicle_bk2_decoder_destroy(radicle_bk2_decoder* decoder);

RADICLE_API radicle_status radicle_bk2_decoder_get_info(const radicle_bk2_decoder* decoder,
                                                          radicle_bk2_decoder_info* out_info);

/* out_rgba requires width * height * 4 bytes; a non-empty out_pcm requires audio_max_packet_size bytes. */
RADICLE_API radicle_status radicle_bk2_decoder_decode_next_frame(radicle_bk2_decoder* decoder,
                                                                 uint8_t* out_rgba,
                                                                 size_t rgba_capacity,
                                                                 uint8_t* out_pcm,
                                                                 size_t pcm_capacity,
                                                                 size_t* out_pcm_bytes,
                                                                 int32_t* out_eof);

RADICLE_API radicle_status radicle_bk2_decoder_seek(radicle_bk2_decoder* decoder,
                                                    uint32_t frame_index);

#ifdef __cplusplus
}
#endif
