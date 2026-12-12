#include "fo4/c_api_video.h"

#include "../core/c_api_internal.hpp"
#include "fo4/video/bink2.hpp"
#include "fo4/video/bink2_decoder.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>

struct radicle_bk2_container {
  fo4::video::Bink2Info info;
};

struct radicle_bk2_decoder {
  std::unique_ptr<fo4::video::Bink2Decoder> decoder;
};

namespace {

using namespace radicle_c_detail;

radicle_bk2_info to_c_info(const fo4::video::Bink2Info& info) noexcept {
  radicle_bk2_info out{};
  for (size_t i = 0; i < 4; ++i) {
    out.signature[i] = static_cast<uint8_t>(info.signature[i]);
  }
  out.file_size = info.file_size;
  out.frame_count = info.frame_count;
  out.max_frame_size = info.max_frame_size;
  out.width = info.width;
  out.height = info.height;
  out.fps_num = info.fps_num;
  out.fps_den = info.fps_den;
  out.flags = info.flags;
  out.data_offset = info.data_offset;
  out.audio_track_count = static_cast<uint32_t>(info.audio_tracks.size());
  out.has_alpha = info.has_alpha ? 1 : 0;
  return out;
}

radicle_bk2_decoder_info to_c_decoder_info(const fo4::video::Bink2Decoder& decoder) noexcept {
  radicle_bk2_decoder_info out{};
  out.width = decoder.width();
  out.height = decoder.height();
  out.frame_count = decoder.frame_count();
  out.current_frame = decoder.current_frame();
  out.fps_num = decoder.fps_num();
  out.fps_den = decoder.fps_den();
  out.has_alpha = decoder.has_alpha() ? 1 : 0;
  out.audio_track_count = decoder.audio_track_count();
  out.active_audio_track = decoder.active_audio_track();
  out.audio_sample_rate = decoder.audio_sample_rate();
  out.audio_channels = decoder.audio_channels();
  out.audio_bits_per_sample = decoder.audio_bits_per_sample();
  out.audio_max_packet_size = decoder.audio_max_packet_size();
  return out;
}

template <typename Body>
radicle_status guard_video(const char* what, Body body) {
  return guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const fo4::video::bink2_unavailable_error& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

}

extern "C" {

radicle_status radicle_bk2_read_info(const uint8_t* bytes,
                                     size_t size,
                                     radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!bytes || size == 0 || !out_info) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_info are required");
  }
  return guard_video("unknown exception while reading Bink 2 info", [&] {
    const auto info = fo4::video::parse_bk2_header(
        std::as_bytes(std::span<const uint8_t>(bytes, size)), false);
    *out_info = to_c_info(info);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_read_file_info(const char* path,
                                          radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!path || !*path || !out_info) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_info are required");
  }
  return guard_video("unknown exception while reading Bink 2 file info", [&] {
    const auto info = fo4::video::read_bk2_file_info(utf8_path(path), false);
    *out_info = to_c_info(info);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_container_open(const uint8_t* bytes,
                                          size_t size,
                                          radicle_bk2_container** out_container) {
  clear_error();
  if (out_container) *out_container = nullptr;
  if (!bytes || size == 0 || !out_container) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_container are required");
  }
  return guard_video("unknown exception while opening Bink 2 container", [&] {
    auto info = fo4::video::parse_bk2_header(
        std::as_bytes(std::span<const uint8_t>(bytes, size)), true);
    auto holder = std::make_unique<radicle_bk2_container>(radicle_bk2_container{std::move(info)});
    *out_container = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_container_open_file(const char* path,
                                               radicle_bk2_container** out_container) {
  clear_error();
  if (out_container) *out_container = nullptr;
  if (!path || !*path || !out_container) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_container are required");
  }
  return guard_video("unknown exception while opening Bink 2 file container", [&] {
    auto info = fo4::video::read_bk2_file_info(utf8_path(path), true);
    auto holder = std::make_unique<radicle_bk2_container>(radicle_bk2_container{std::move(info)});
    *out_container = holder.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_bk2_container_destroy(radicle_bk2_container* container) {
  delete container;
}

radicle_status radicle_bk2_container_get_info(const radicle_bk2_container* container,
                                              radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!container || !out_info) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container and out_info are required");
  }
  *out_info = to_c_info(container->info);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_bk2_container_audio_tracks(const radicle_bk2_container* container,
                                                  radicle_bk2_audio_track** out_tracks,
                                                  size_t* out_count) {
  clear_error();
  if (out_tracks) *out_tracks = nullptr;
  if (out_count) *out_count = 0;
  if (!container || !out_tracks || !out_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container, out_tracks and out_count are required");
  }
  return guard_video("unknown exception while reading Bink 2 audio tracks", [&] {
    const auto& tracks = container->info.audio_tracks;
    if (tracks.empty()) return RADICLE_STATUS_OK;
    auto* buffer = static_cast<radicle_bk2_audio_track*>(
        std::malloc(tracks.size() * sizeof(radicle_bk2_audio_track)));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate Bink 2 audio tracks");
    for (size_t i = 0; i < tracks.size(); ++i) {
      buffer[i] = radicle_bk2_audio_track{
          tracks[i].track_id,
          tracks[i].max_decoded_size,
          tracks[i].sample_rate,
          tracks[i].flags,
          tracks[i].channels(),
          static_cast<uint16_t>(tracks[i].uses_dct() ? 1 : 0),
      };
    }
    *out_tracks = buffer;
    *out_count = tracks.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_free_bk2_audio_tracks(radicle_bk2_audio_track* tracks) {
  std::free(tracks);
}

radicle_status radicle_bk2_container_frames(const radicle_bk2_container* container,
                                            radicle_bk2_frame_entry** out_frames,
                                            size_t* out_count) {
  clear_error();
  if (out_frames) *out_frames = nullptr;
  if (out_count) *out_count = 0;
  if (!container || !out_frames || !out_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container, out_frames and out_count are required");
  }
  return guard_video("unknown exception while reading Bink 2 frame table", [&] {
    const auto& frames = container->info.frames;
    if (frames.empty()) return RADICLE_STATUS_OK;
    auto* buffer = static_cast<radicle_bk2_frame_entry*>(
        std::malloc(frames.size() * sizeof(radicle_bk2_frame_entry)));
    if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate Bink 2 frame entries");
    for (size_t i = 0; i < frames.size(); ++i) {
      buffer[i] = radicle_bk2_frame_entry{
          frames[i].offset,
          frames[i].size,
          frames[i].keyframe ? 1 : 0,
      };
    }
    *out_frames = buffer;
    *out_count = frames.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_free_bk2_frames(radicle_bk2_frame_entry* frames) {
  std::free(frames);
}

radicle_status radicle_bk2_runtime_available(const char* library_path,
                                             int32_t* out_available) {
  clear_error();
  if (out_available) *out_available = 0;
  if (!out_available) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_available is required");
  }
  return guard_video("unknown exception while probing Bink 2 runtime", [&] {
    const std::filesystem::path path =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    *out_available = fo4::video::bink2_runtime_available(path) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_file(const char* path,
                                             const char* library_path,
                                             int32_t audio_track_index,
                                             radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!path || !*path || !out_decoder) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_decoder are required");
  }
  return guard_video("unknown exception while opening Bink 2 file decoder", [&] {
    const std::filesystem::path lib =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    auto dec = fo4::video::Bink2Decoder::open_file(utf8_path(path), lib, audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_memory(const uint8_t* bytes,
                                               size_t size,
                                               const char* library_path,
                                               int32_t audio_track_index,
                                               radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!bytes || size == 0 || !out_decoder) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_decoder are required");
  }
  return guard_video("unknown exception while opening Bink 2 memory decoder", [&] {
    const std::filesystem::path lib =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    auto dec = fo4::video::Bink2Decoder::open_memory(
        std::as_bytes(std::span<const uint8_t>(bytes, size)), lib, audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_file_native(const char* path,
                                                    int32_t audio_track_index,
                                                    radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!path || !*path || !out_decoder) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_decoder are required");
  }
  return guard_video("unknown exception while opening native Bink 2 file decoder", [&] {
    auto dec = fo4::video::Bink2Decoder::open_file_native(utf8_path(path), audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_memory_native(const uint8_t* bytes,
                                                      size_t size,
                                                      int32_t audio_track_index,
                                                      radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!bytes || size == 0 || !out_decoder) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_decoder are required");
  }
  return guard_video("unknown exception while opening native Bink 2 memory decoder", [&] {
    auto dec = fo4::video::Bink2Decoder::open_memory_native(
        std::as_bytes(std::span<const uint8_t>(bytes, size)), audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_bk2_decoder_destroy(radicle_bk2_decoder* decoder) {
  delete decoder;
}

radicle_status radicle_bk2_decoder_get_info(const radicle_bk2_decoder* decoder,
                                              radicle_bk2_decoder_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!decoder || !decoder->decoder || !out_info) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder and out_info are required");
  }
  *out_info = to_c_decoder_info(*decoder->decoder);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_bk2_decoder_decode_next_frame(radicle_bk2_decoder* decoder,
                                                       uint8_t* out_rgba,
                                                       size_t rgba_capacity,
                                                       uint8_t* out_pcm,
                                                       size_t pcm_capacity,
                                                       size_t* out_pcm_bytes,
                                                       int32_t* out_eof) {
  clear_error();
  if (out_pcm_bytes) *out_pcm_bytes = 0;
  if (out_eof) *out_eof = 0;
  if (!decoder || !decoder->decoder || !out_rgba || !out_pcm_bytes || !out_eof) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder, out_rgba, out_pcm_bytes and out_eof are required");
  }
  if (pcm_capacity > 0 && !out_pcm) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_pcm is required when pcm_capacity > 0");
  }
  return guard_video("unknown exception while decoding Bink 2 frame", [&] {
    size_t pcm_written = 0;
    const std::span<std::byte> rgba_span(reinterpret_cast<std::byte*>(out_rgba), rgba_capacity);
    const std::span<std::byte> pcm_span =
        (out_pcm && pcm_capacity > 0)
            ? std::span<std::byte>(reinterpret_cast<std::byte*>(out_pcm), pcm_capacity)
            : std::span<std::byte>{};
    const bool decoded = decoder->decoder->decode_next_frame(rgba_span, pcm_span, pcm_written);
    *out_pcm_bytes = pcm_written;
    *out_eof = decoded ? 0 : 1;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_seek(radicle_bk2_decoder* decoder,
                                          uint32_t frame_index) {
  clear_error();
  if (!decoder || !decoder->decoder) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder is required");
  }
  return guard_video("unknown exception while seeking Bink 2 decoder", [&] {
    decoder->decoder->seek_frame(frame_index);
    return RADICLE_STATUS_OK;
  });
}

}
