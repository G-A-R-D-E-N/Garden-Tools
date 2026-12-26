#include "fo4/video/bink2_decoder.hpp"

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fo4::video {

namespace {

#ifdef _WIN32

constexpr std::uint32_t kBinkSndTrack = 0x00004000u;
constexpr std::uint32_t kBinkNoSkip = 0x00080000u;
constexpr std::uint32_t kBinkFromMemory = 0x04000000u;
constexpr std::uint32_t kBinkSurface32R = 4u;
constexpr std::uint32_t kBinkSurface32Ra = 6u;

struct NativeBinkTrack {
  std::uint32_t frequency;
  std::uint32_t bits;
  std::uint32_t channels;
  std::uint32_t max_size;
};

using FnBinkOpen = void* (*)(const char* name, std::uint32_t flags);
using FnBinkClose = void (*)(void* bnk);
using FnBinkDoFrame = std::int32_t (*)(void* bnk);
using FnBinkNextFrame = void (*)(void* bnk);
using FnBinkCopyToBuffer = std::int32_t (*)(void* bnk,
                                          void* dest,
                                          std::int32_t dest_pitch,
                                          std::uint32_t dest_height,
                                          std::uint32_t dest_x,
                                          std::uint32_t dest_y,
                                          std::uint32_t flags);
using FnBinkGoto = void (*)(void* bnk, std::uint32_t frame, std::int32_t flags);
using FnBinkGetError = const char* (*)(void);
using FnBinkSetSoundTrack = void (*)(std::uint32_t total_tracks, std::uint32_t* tracks);
using FnBinkOpenTrack = NativeBinkTrack* (*)(void* bnk, std::uint32_t track_index);
using FnBinkCloseTrack = void (*)(NativeBinkTrack* track);
using FnBinkGetTrackData = std::uint32_t (*)(NativeBinkTrack* track, void* dest);

struct BinkRuntimeApi {
  HMODULE module{nullptr};
  FnBinkOpen open{nullptr};
  FnBinkClose close{nullptr};
  FnBinkDoFrame do_frame{nullptr};
  FnBinkNextFrame next_frame{nullptr};
  FnBinkCopyToBuffer copy_to_buffer{nullptr};
  FnBinkGoto goto_frame{nullptr};
  FnBinkGetError get_error{nullptr};
  FnBinkSetSoundTrack set_sound_track{nullptr};
  FnBinkOpenTrack open_track{nullptr};
  FnBinkCloseTrack close_track{nullptr};
  FnBinkGetTrackData get_track_data{nullptr};
};

template <typename Fn>
bool load_symbol(HMODULE module, const char* name, Fn& out) noexcept {
  const FARPROC proc = GetProcAddress(module, name);
  if (!proc) return false;
  out = reinterpret_cast<Fn>(reinterpret_cast<void*>(proc));
  return true;
}

std::wstring lowercase_wide(std::wstring value) {
  for (wchar_t& ch : value) {
    ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
  }
  return value;
}

const BinkRuntimeApi* get_cached_runtime(const std::filesystem::path& library_path) {
  std::filesystem::path resolved = library_path;
  DWORD load_flags = LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
  if (resolved.empty()) {
    resolved = L"bink2w64.dll";
  } else {
    std::error_code ec;
    if (std::filesystem::is_directory(resolved, ec)) {
      resolved /= L"bink2w64.dll";
    }
    std::filesystem::path canonical = std::filesystem::weakly_canonical(resolved, ec);
    if (ec) {
      ec.clear();
      canonical = std::filesystem::absolute(resolved, ec);
      if (ec) return nullptr;
    }
    resolved = std::move(canonical);
    load_flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
  }

  const std::wstring cache_key = lowercase_wide(resolved.native());
  static std::mutex cache_mutex;
  static std::unordered_map<std::wstring, std::unique_ptr<BinkRuntimeApi>> cache;

  std::lock_guard<std::mutex> lock(cache_mutex);
  if (const auto it = cache.find(cache_key); it != cache.end()) {
    return it->second.get();
  }

  HMODULE mod = LoadLibraryExW(resolved.c_str(), nullptr, load_flags);
  if (!mod) return nullptr;

  auto api = std::make_unique<BinkRuntimeApi>();
  api->module = mod;
  const bool ok = load_symbol(mod, "BinkOpen", api->open) &&
                  load_symbol(mod, "BinkClose", api->close) &&
                  load_symbol(mod, "BinkDoFrame", api->do_frame) &&
                  load_symbol(mod, "BinkNextFrame", api->next_frame) &&
                  load_symbol(mod, "BinkCopyToBuffer", api->copy_to_buffer) &&
                  load_symbol(mod, "BinkGoto", api->goto_frame) &&
                  load_symbol(mod, "BinkGetError", api->get_error) &&
                  load_symbol(mod, "BinkOpenTrack", api->open_track) &&
                  load_symbol(mod, "BinkCloseTrack", api->close_track) &&
                  load_symbol(mod, "BinkGetTrackData", api->get_track_data);
  if (!ok) {
    FreeLibrary(mod);
    return nullptr;
  }
  (void)load_symbol(mod, "BinkSetSoundTrack", api->set_sound_track);

  const BinkRuntimeApi* raw = api.get();
  cache.emplace(cache_key, std::move(api));
  return raw;
}

std::mutex& bink_open_mutex() {
  static std::mutex mutex;
  return mutex;
}

void* open_bink_handle(const BinkRuntimeApi& api, const char* source, std::uint32_t base_flags) {
  std::lock_guard<std::mutex> lock(bink_open_mutex());
  std::uint32_t flags = base_flags | kBinkNoSkip;
  if (api.set_sound_track) {
    api.set_sound_track(0u, nullptr);
    flags |= kBinkSndTrack;
  }
  return api.open(source, flags);
}

std::string to_ansi_path(const std::filesystem::path& path, bool& exact) {
  exact = false;
  const std::wstring& wide = path.native();
  if (wide.empty()) return {};
  BOOL used_default = FALSE;
  const int needed = WideCharToMultiByte(
      CP_ACP, WC_NO_BEST_FIT_CHARS, wide.c_str(), static_cast<int>(wide.size()),
      nullptr, 0, nullptr, &used_default);
  if (needed > 0 && !used_default) {
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide.c_str(), static_cast<int>(wide.size()),
                        out.data(), needed, nullptr, nullptr);
    exact = true;
    return out;
  }

  const DWORD short_len = GetShortPathNameW(wide.c_str(), nullptr, 0);
  if (short_len > 0) {
    std::wstring short_wide(short_len, L'\0');
    if (GetShortPathNameW(wide.c_str(), short_wide.data(), short_len) > 0) {
      short_wide.resize(std::wcslen(short_wide.c_str()));
      used_default = FALSE;
      const int short_needed = WideCharToMultiByte(
          CP_ACP, WC_NO_BEST_FIT_CHARS, short_wide.c_str(), static_cast<int>(short_wide.size()),
          nullptr, 0, nullptr, &used_default);
      if (short_needed > 0 && !used_default) {
        std::string out(static_cast<std::size_t>(short_needed), '\0');
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, short_wide.c_str(),
                            static_cast<int>(short_wide.size()), out.data(), short_needed, nullptr, nullptr);
        exact = true;
        return out;
      }
    }
  }
  return {};
}

#endif

}

struct Bink2Decoder::Impl {
  bool native_mode{false};
  Bink2Info info{};
  std::uint32_t current_frame{0};
  int active_audio_track{-1};
  std::uint32_t audio_sample_rate{0};
  std::uint16_t audio_channels{0};
  std::uint16_t audio_bits_per_sample{0};
  std::uint32_t audio_max_packet_size{0};

  std::vector<std::byte> owned_buffer;
  std::ifstream file_stream;
  std::vector<std::byte> frame_scratch;
  std::unique_ptr<Bink2VideoDecoder> video_decoder;
  std::unique_ptr<Bink2AudioDecoder> audio_decoder;
  Bink2VideoFrame video_frame;
  std::vector<std::int16_t> pcm_samples;

#ifdef _WIN32
  const BinkRuntimeApi* api{nullptr};
  void* bink{nullptr};
  NativeBinkTrack* track{nullptr};
  std::vector<std::byte> scratch_rgba;
  std::vector<std::byte> scratch_pcm;

  ~Impl() {
    if (track && api && api->close_track) {
      api->close_track(track);
      track = nullptr;
    }
    if (bnk_active() && api && api->close) {
      api->close(bink);
      bink = nullptr;
    }
  }

  [[nodiscard]] bool bnk_active() const noexcept { return bink != nullptr; }
#endif
};

namespace {

void init_native_decoder(Bink2Decoder::Impl& impl, int audio_track_index) {
  if (audio_track_index > 0 &&
      static_cast<std::size_t>(audio_track_index) >= impl.info.audio_tracks.size()) {
    throw std::invalid_argument("audio_track_index is out of range");
  }
  impl.native_mode = true;
  impl.video_decoder = std::make_unique<Bink2VideoDecoder>(impl.info);
  if (audio_track_index >= 0 && !impl.info.audio_tracks.empty()) {
    const auto& track = impl.info.audio_tracks[static_cast<std::size_t>(audio_track_index)];
    impl.active_audio_track = audio_track_index;
    impl.audio_sample_rate = track.sample_rate;
    impl.audio_channels = track.channels();
    impl.audio_bits_per_sample = 16u;
    impl.audio_max_packet_size = track.max_decoded_size;
    impl.audio_decoder =
        std::make_unique<Bink2AudioDecoder>(track.sample_rate, track.channels(), track.uses_dct());
  }
}

std::span<const std::byte> read_native_frame_bytes(Bink2Decoder::Impl& impl, std::uint32_t frame_index) {
  const auto& entry = impl.info.frames[frame_index];
  if (!impl.owned_buffer.empty()) {
    if (entry.offset > impl.owned_buffer.size() || entry.size > impl.owned_buffer.size() - entry.offset) {
      throw fo4::parse_error(entry.offset, "Bink 2 frame extends past memory buffer");
    }
    return std::span<const std::byte>(impl.owned_buffer).subspan(entry.offset, entry.size);
  }
  impl.frame_scratch.resize(entry.size);
  impl.file_stream.clear();
  impl.file_stream.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
  if (!impl.file_stream ||
      (entry.size > 0u &&
       !impl.file_stream.read(reinterpret_cast<char*>(impl.frame_scratch.data()),
                              static_cast<std::streamsize>(entry.size)))) {
    throw std::filesystem::filesystem_error(
        "failed to read Bink 2 frame", std::make_error_code(std::errc::io_error));
  }
  return std::span<const std::byte>(impl.frame_scratch);
}

#ifdef _WIN32

void open_selected_audio_track(Bink2Decoder::Impl& impl, int audio_track_index) {
  if (audio_track_index < 0 || impl.info.audio_tracks.empty()) {
    return;
  }
  impl.track = impl.api->open_track(impl.bink, static_cast<std::uint32_t>(audio_track_index));
  if (!impl.track) {
    const char* err = impl.api->get_error ? impl.api->get_error() : nullptr;
    throw fo4::parse_error(0, err && *err ? std::string("BinkOpenTrack failed: ") + err : "BinkOpenTrack failed");
  }
  impl.active_audio_track = audio_track_index;
  impl.audio_sample_rate = impl.track->frequency;
  impl.audio_channels = static_cast<std::uint16_t>(impl.track->channels);
  impl.audio_bits_per_sample = static_cast<std::uint16_t>(impl.track->bits);
  impl.audio_max_packet_size = (std::max)(impl.track->max_size,
                                          impl.info.audio_tracks[static_cast<std::size_t>(audio_track_index)].max_decoded_size);
}

#endif

}

bool bink2_runtime_available(const std::filesystem::path& library_path) {
#ifdef _WIN32
  return get_cached_runtime(library_path) != nullptr;
#else
  (void)library_path;
  return false;
#endif
}

Bink2Decoder::Bink2Decoder(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Bink2Decoder::~Bink2Decoder() = default;
Bink2Decoder::Bink2Decoder(Bink2Decoder&&) noexcept = default;
Bink2Decoder& Bink2Decoder::operator=(Bink2Decoder&&) noexcept = default;

std::unique_ptr<Bink2Decoder> Bink2Decoder::open_file(
    const std::filesystem::path& bk2_path,
    const std::filesystem::path& library_path,
    int audio_track_index) {
  if (bk2_path.empty()) {
    throw std::invalid_argument("bk2_path is required");
  }
  const Bink2Info info = read_bk2_file_info(bk2_path, true);

#ifdef _WIN32
  if (audio_track_index > 0 &&
      static_cast<std::size_t>(audio_track_index) >= info.audio_tracks.size()) {
    throw std::invalid_argument("audio_track_index is out of range");
  }

  const BinkRuntimeApi* api = get_cached_runtime(library_path);
  if (!api) {
    throw bink2_unavailable_error("bink2w64.dll runtime is not available");
  }

  auto impl = std::make_unique<Impl>();
  impl->api = api;
  impl->info = info;

  bool exact = false;
  const std::string ansi_path = to_ansi_path(bk2_path, exact);
  if (exact) {
    impl->bink = open_bink_handle(*impl->api, ansi_path.c_str(), 0u);
  } else {
    std::ifstream stream(bk2_path, std::ios::binary | std::ios::ate);
    if (!stream) {
      throw std::filesystem::filesystem_error(
          "failed to open Bink 2 file", bk2_path, std::make_error_code(std::errc::io_error));
    }
    const auto sz = static_cast<std::size_t>(stream.tellg());
    stream.seekg(0, std::ios::beg);
    impl->owned_buffer.resize(sz);
    if (sz > 0 && !stream.read(reinterpret_cast<char*>(impl->owned_buffer.data()), static_cast<std::streamsize>(sz))) {
      throw std::filesystem::filesystem_error(
          "failed to read Bink 2 file", bk2_path, std::make_error_code(std::errc::io_error));
    }
    impl->bink = open_bink_handle(
        *impl->api, reinterpret_cast<const char*>(impl->owned_buffer.data()), kBinkFromMemory);
  }

  if (!impl->bink) {
    const char* err = impl->api->get_error ? impl->api->get_error() : nullptr;
    throw fo4::parse_error(0, err && *err ? std::string("BinkOpen failed: ") + err : "BinkOpen failed");
  }

  open_selected_audio_track(*impl, audio_track_index);

  return std::unique_ptr<Bink2Decoder>(new Bink2Decoder(std::move(impl)));
#else
  (void)info;
  (void)library_path;
  (void)audio_track_index;
  throw bink2_unavailable_error("bink2w64.dll runtime is only supported on Windows");
#endif
}

std::unique_ptr<Bink2Decoder> Bink2Decoder::open_memory(
    std::span<const std::byte> bytes,
    const std::filesystem::path& library_path,
    int audio_track_index) {
  if (bytes.empty()) {
    throw std::invalid_argument("bytes must not be empty");
  }
  const Bink2Info info = parse_bk2_header(bytes, true);

#ifdef _WIN32
  if (audio_track_index > 0 &&
      static_cast<std::size_t>(audio_track_index) >= info.audio_tracks.size()) {
    throw std::invalid_argument("audio_track_index is out of range");
  }

  const BinkRuntimeApi* api = get_cached_runtime(library_path);
  if (!api) {
    throw bink2_unavailable_error("bink2w64.dll runtime is not available");
  }

  auto impl = std::make_unique<Impl>();
  impl->api = api;
  impl->info = info;
  impl->owned_buffer.assign(bytes.begin(), bytes.end());
  impl->bink = open_bink_handle(
      *impl->api, reinterpret_cast<const char*>(impl->owned_buffer.data()), kBinkFromMemory);
  if (!impl->bink) {
    const char* err = impl->api->get_error ? impl->api->get_error() : nullptr;
    throw fo4::parse_error(0, err && *err ? std::string("BinkOpen failed: ") + err : "BinkOpen failed");
  }

  open_selected_audio_track(*impl, audio_track_index);

  return std::unique_ptr<Bink2Decoder>(new Bink2Decoder(std::move(impl)));
#else
  (void)library_path;
  (void)audio_track_index;
  throw bink2_unavailable_error("bink2w64.dll runtime is only supported on Windows");
#endif
}

std::unique_ptr<Bink2Decoder> Bink2Decoder::open_file_native(
    const std::filesystem::path& bk2_path,
    int audio_track_index) {
  if (bk2_path.empty()) {
    throw std::invalid_argument("bk2_path is required");
  }
  const Bink2Info info = read_bk2_file_info(bk2_path, true);
  auto impl = std::make_unique<Impl>();
  impl->info = info;
  impl->file_stream.open(bk2_path, std::ios::binary);
  if (!impl->file_stream) {
    throw std::filesystem::filesystem_error(
        "failed to open Bink 2 file", bk2_path, std::make_error_code(std::errc::io_error));
  }
  init_native_decoder(*impl, audio_track_index);
  return std::unique_ptr<Bink2Decoder>(new Bink2Decoder(std::move(impl)));
}

std::unique_ptr<Bink2Decoder> Bink2Decoder::open_memory_native(
    std::span<const std::byte> bytes,
    int audio_track_index) {
  if (bytes.empty()) {
    throw std::invalid_argument("bytes must not be empty");
  }
  const Bink2Info info = parse_bk2_header(bytes, true);
  auto impl = std::make_unique<Impl>();
  impl->info = info;
  impl->owned_buffer.assign(bytes.begin(), bytes.end());
  init_native_decoder(*impl, audio_track_index);
  return std::unique_ptr<Bink2Decoder>(new Bink2Decoder(std::move(impl)));
}

std::uint32_t Bink2Decoder::width() const noexcept { return impl_->info.width; }

std::uint32_t Bink2Decoder::height() const noexcept { return impl_->info.height; }

std::uint32_t Bink2Decoder::frame_count() const noexcept { return impl_->info.frame_count; }

std::uint32_t Bink2Decoder::current_frame() const noexcept { return impl_->current_frame; }

std::uint32_t Bink2Decoder::fps_num() const noexcept { return impl_->info.fps_num; }

std::uint32_t Bink2Decoder::fps_den() const noexcept { return impl_->info.fps_den; }

bool Bink2Decoder::has_alpha() const noexcept { return impl_->info.has_alpha; }

std::uint32_t Bink2Decoder::audio_track_count() const noexcept {
  return static_cast<std::uint32_t>(impl_->info.audio_tracks.size());
}

int Bink2Decoder::active_audio_track() const noexcept { return impl_->active_audio_track; }

std::uint32_t Bink2Decoder::audio_sample_rate() const noexcept { return impl_->audio_sample_rate; }

std::uint16_t Bink2Decoder::audio_channels() const noexcept { return impl_->audio_channels; }

std::uint16_t Bink2Decoder::audio_bits_per_sample() const noexcept { return impl_->audio_bits_per_sample; }

std::uint32_t Bink2Decoder::audio_max_packet_size() const noexcept { return impl_->audio_max_packet_size; }

bool Bink2Decoder::decode_next_frame(std::span<std::byte> out_rgba,
                                     std::span<std::byte> out_pcm,
                                     std::size_t& out_pcm_bytes) {
  out_pcm_bytes = 0;
  if (impl_->native_mode) {
    if (impl_->current_frame >= impl_->info.frame_count ||
        impl_->current_frame >= impl_->info.frames.size()) {
      return false;
    }

    const std::size_t rgba_needed =
        static_cast<std::size_t>(impl_->info.width) * static_cast<std::size_t>(impl_->info.height) * 4u;
    if (out_rgba.size() < rgba_needed) {
      throw std::invalid_argument("RGBA destination buffer is smaller than width * height * 4");
    }
    if (impl_->audio_decoder && !out_pcm.empty() &&
        impl_->audio_max_packet_size > 0u && out_pcm.size() < impl_->audio_max_packet_size) {
      throw std::invalid_argument("PCM destination buffer is smaller than audio_max_packet_size");
    }

    const auto& entry = impl_->info.frames[impl_->current_frame];
    const auto frame_span = read_native_frame_bytes(*impl_, impl_->current_frame);
    const auto packets = demux_bk2_frame(frame_span, impl_->info.audio_tracks.size());
    if (!impl_->video_decoder->decode_frame(packets.video_packet, entry.keyframe, impl_->video_frame)) {
      throw fo4::parse_error(entry.offset, "Bink 2 video frame decode failed");
    }
    if (!impl_->video_decoder->last_slices_in_sync()) {
      throw fo4::parse_error(entry.offset, "Bink 2 video slices out of sync");
    }
    convert_bink2_frame_to_rgba8(
        impl_->video_frame,
        std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(out_rgba.data()), rgba_needed));

    if (impl_->audio_decoder && impl_->active_audio_track >= 0) {
      const std::size_t track_idx = static_cast<std::size_t>(impl_->active_audio_track);
      if (track_idx < packets.audio_packets.size() && !packets.audio_packets[track_idx].empty()) {
        impl_->pcm_samples.clear();
        if (!impl_->audio_decoder->decode_packet(packets.audio_packets[track_idx], impl_->pcm_samples)) {
          throw fo4::parse_error(entry.offset, "Bink 2 audio packet decode failed");
        }
        if (!out_pcm.empty() && !impl_->pcm_samples.empty()) {
          const std::size_t pcm_bytes = impl_->pcm_samples.size() * sizeof(std::int16_t);
          if (pcm_bytes > out_pcm.size()) {
            throw std::invalid_argument("PCM destination buffer is smaller than decoded audio packet");
          }
          std::memcpy(out_pcm.data(), impl_->pcm_samples.data(), pcm_bytes);
          out_pcm_bytes = pcm_bytes;
        }
      }
    }

    ++impl_->current_frame;
    return true;
  }

#ifdef _WIN32
  if (impl_->current_frame >= impl_->info.frame_count) {
    return false;
  }

  const std::size_t row_bytes = static_cast<std::size_t>(impl_->info.width) * 4u;
  const std::size_t rgba_needed = row_bytes * static_cast<std::size_t>(impl_->info.height);
  if (out_rgba.size() < rgba_needed) {
    throw std::invalid_argument("RGBA destination buffer is smaller than width * height * 4");
  }
  if (impl_->track && !out_pcm.empty() && out_pcm.size() < impl_->audio_max_packet_size) {
    throw std::invalid_argument("PCM destination buffer is smaller than audio_max_packet_size");
  }

  const bool caller_aligned =
      (reinterpret_cast<std::uintptr_t>(out_rgba.data()) & std::uintptr_t{31}) == 0u &&
      (row_bytes & std::size_t{31}) == 0u;
  std::byte* copy_dest = out_rgba.data();
  std::size_t copy_pitch = row_bytes;
  if (!caller_aligned) {
    copy_pitch = (row_bytes + 31u) & ~std::size_t{31};
    const std::size_t scratch_bytes = copy_pitch * static_cast<std::size_t>(impl_->info.height) + 31u;
    if (impl_->scratch_rgba.size() < scratch_bytes) {
      impl_->scratch_rgba.resize(scratch_bytes);
    }
    const auto base = reinterpret_cast<std::uintptr_t>(impl_->scratch_rgba.data());
    copy_dest = reinterpret_cast<std::byte*>((base + 31u) & ~std::uintptr_t{31});
  }

  impl_->api->do_frame(impl_->bink);
  const std::uint32_t surface_flag = impl_->info.has_alpha ? kBinkSurface32Ra : kBinkSurface32R;
  impl_->api->copy_to_buffer(
      impl_->bink, copy_dest, static_cast<std::int32_t>(copy_pitch), impl_->info.height, 0u, 0u, surface_flag);

  if (!caller_aligned) {
    for (std::uint32_t y = 0; y < impl_->info.height; ++y) {
      std::memcpy(out_rgba.data() + static_cast<std::size_t>(y) * row_bytes,
                  copy_dest + static_cast<std::size_t>(y) * copy_pitch,
                  row_bytes);
    }
  }

  if (!impl_->info.has_alpha) {
    auto* px = reinterpret_cast<std::uint8_t*>(out_rgba.data());
    for (std::size_t i = 3; i < rgba_needed; i += 4) {
      px[i] = 0xFFu;
    }
  }

  if (impl_->track && !out_pcm.empty() && impl_->audio_max_packet_size > 0u) {
    const std::size_t pcm_scratch_bytes = static_cast<std::size_t>(impl_->audio_max_packet_size) + 63u;
    if (impl_->scratch_pcm.size() < pcm_scratch_bytes) {
      impl_->scratch_pcm.resize(pcm_scratch_bytes);
    }
    const auto pcm_base = reinterpret_cast<std::uintptr_t>(impl_->scratch_pcm.data());
    auto* aligned_pcm = reinterpret_cast<std::byte*>((pcm_base + 31u) & ~std::uintptr_t{31});
    const std::size_t written = impl_->api->get_track_data(impl_->track, aligned_pcm);
    const std::size_t to_copy = (std::min)(written, out_pcm.size());
    if (to_copy > 0u) {
      std::memcpy(out_pcm.data(), aligned_pcm, to_copy);
    }
    out_pcm_bytes = to_copy;
  }

  ++impl_->current_frame;
  if (impl_->current_frame < impl_->info.frame_count) {
    impl_->api->next_frame(impl_->bink);
  }
  return true;
#else
  (void)out_rgba;
  (void)out_pcm;
  return false;
#endif
}

void Bink2Decoder::seek_frame(std::uint32_t frame_index) {
  if (impl_->native_mode) {
    if (frame_index >= impl_->info.frame_count ||
        frame_index >= impl_->info.frames.size()) {
      throw std::invalid_argument("frame_index is out of range");
    }
    std::uint32_t kf = frame_index;
    while (kf > 0u && !impl_->info.frames[kf].keyframe) {
      --kf;
    }
    impl_->video_decoder->reset();
    if (impl_->audio_decoder) {
      impl_->audio_decoder->reset();
    }
    for (std::uint32_t f = kf; f < frame_index; ++f) {
      const auto frame_span = read_native_frame_bytes(*impl_, f);
      const auto packets = demux_bk2_frame(frame_span, impl_->info.audio_tracks.size());
      if (!impl_->video_decoder->decode_frame(
              packets.video_packet, impl_->info.frames[f].keyframe, impl_->video_frame)) {
        throw fo4::parse_error(impl_->info.frames[f].offset, "Bink 2 video frame decode failed during seek");
      }
      if (!impl_->video_decoder->last_slices_in_sync()) {
        throw fo4::parse_error(impl_->info.frames[f].offset, "Bink 2 video slices out of sync during seek");
      }
    }
    impl_->current_frame = frame_index;
    return;
  }
#ifdef _WIN32
  if (frame_index >= impl_->info.frame_count) {
    throw std::invalid_argument("frame_index is out of range");
  }
  impl_->api->goto_frame(impl_->bink, frame_index + 1u, 0);
  impl_->current_frame = frame_index;
#else
  (void)frame_index;
  throw bink2_unavailable_error("bink2w64.dll runtime is only supported on Windows");
#endif
}

}
