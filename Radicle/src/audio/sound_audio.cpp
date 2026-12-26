#include <cstddef>
#include <cstdint>
#include <span>

#include "fo4/audio/sound_container.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/core/signature.hpp"

namespace fo4::audio {
namespace {

constexpr Signature k_fuze = Signature::from_string("FUZE");
constexpr Signature k_riff = Signature::from_string("RIFF");
constexpr Signature k_xwma = Signature::from_string("XWMA");
constexpr Signature k_fmt = Signature::from_string("fmt ");
constexpr Signature k_dpds = Signature::from_string("dpds");
constexpr Signature k_data = Signature::from_string("data");

constexpr std::size_t k_fuz_header_size = 12;
constexpr std::size_t k_riff_size_base = 8;
constexpr std::size_t k_chunk_header_size = 8;
constexpr std::size_t k_wma_v2_format_size = 18;
constexpr std::uint32_t k_fuz_version = 1;

std::size_t padded(std::size_t size) { return size + (size & 1u); }

Signature peek_signature(const binary::Cursor& cursor) {
  const auto bytes = cursor.peek(4);
  return Signature{
      static_cast<char>(std::to_integer<std::uint8_t>(bytes[0])),
      static_cast<char>(std::to_integer<std::uint8_t>(bytes[1])),
      static_cast<char>(std::to_integer<std::uint8_t>(bytes[2])),
      static_cast<char>(std::to_integer<std::uint8_t>(bytes[3]))};
}

[[noreturn]] void fail(std::size_t offset, const char* message) {
  throw parse_error(offset, message);
}

}

SoundContainer parse_sound_container(std::span<const std::byte> bytes) {
  SoundContainer container;
  binary::Cursor cursor{bytes};

  if (peek_signature(cursor) == k_fuze) {
    container.fuz = true;
    cursor.seek(4);
    if (cursor.read_u32() != k_fuz_version) {
      fail(4, "FUZE version is not 1");
    }
    const auto lip_size = cursor.read_u32();
    if (lip_size > cursor.remaining()) {
      fail(8, "FUZE lip size exceeds the remaining data");
    }
    container.lip_offset = k_fuz_header_size;
    container.lip_size = lip_size;
    cursor.seek(k_fuz_header_size + lip_size);
  }

  container.riff_offset = cursor.position();
  if (peek_signature(cursor) != k_riff) {
    fail(container.riff_offset, "sound payload is not a RIFF stream");
  }
  cursor.seek(container.riff_offset + 4);
  container.riff_size = cursor.read_u32();
  const auto riff_end = container.riff_offset + k_riff_size_base +
                        static_cast<std::size_t>(container.riff_size);
  if (riff_end > bytes.size()) {
    fail(container.riff_offset + 4,
         "RIFF size runs past the end of the buffer");
  }
  if (riff_end != bytes.size()) {
    fail(riff_end, "trailing bytes after the RIFF stream");
  }
  if (cursor.read_signature() != k_xwma) {
    fail(container.riff_offset + 8, "RIFF form is not XWMA");
  }

  bool have_fmt = false;
  bool have_dpds = false;
  bool have_data = false;
  while (cursor.position() < riff_end) {
    const auto chunk_offset = cursor.position();
    if (riff_end - chunk_offset < k_chunk_header_size) {
      fail(chunk_offset, "truncated RIFF chunk header");
    }
    const auto id = cursor.read_signature();
    const auto size = cursor.read_u32();
    const auto payload_offset = cursor.position();
    const auto padded_size = padded(static_cast<std::size_t>(size));
    if (padded_size > riff_end - payload_offset) {
      fail(chunk_offset, "RIFF chunk runs past the end of the stream");
    }
    if (id == k_fmt) {
      if (have_fmt) {
        fail(chunk_offset, "duplicate fmt chunk");
      }
      if (size != k_wma_v2_format_size) {
        fail(chunk_offset + 4,
             "fmt chunk is not a bare 18-byte WAVEFORMATEX");
      }
      auto& format = container.format;
      format.format_tag = cursor.read_u16();
      format.channels = cursor.read_u16();
      format.sample_rate = cursor.read_u32();
      format.average_bytes_per_second = cursor.read_u32();
      format.block_align = cursor.read_u16();
      format.bits_per_sample = cursor.read_u16();
      if (format.format_tag != k_wma_v2_format_tag) {
        fail(payload_offset, "format tag is not WMA v2");
      }
      if (format.channels == 0) {
        fail(payload_offset + 2, "channel count is zero");
      }
      if (format.sample_rate == 0) {
        fail(payload_offset + 4, "sample rate is zero");
      }
      if (format.average_bytes_per_second == 0) {
        fail(payload_offset + 8, "byte rate is zero");
      }
      if (format.block_align == 0) {
        fail(payload_offset + 12, "block alignment is zero");
      }
      if (format.bits_per_sample != 16) {
        fail(payload_offset + 14, "bits per sample is not 16");
      }
      if (cursor.read_u16() != 0) {
        fail(payload_offset + 16,
             "fmt declares a WAVEFORMATEX extension with no room for "
             "it");
      }
      have_fmt = true;
    } else if (id == k_dpds) {
      if (have_dpds) {
        fail(chunk_offset, "duplicate dpds chunk");
      }
      if (size == 0 || (size % 4) != 0) {
        fail(chunk_offset + 4,
             "dpds chunk is not a whole number of packets");
      }
      container.packet_count = static_cast<std::size_t>(size) / 4;
      have_dpds = true;
    } else if (id == k_data) {
      if (have_data) {
        fail(chunk_offset, "duplicate data chunk");
      }
      if (size == 0) {
        fail(chunk_offset + 4, "data chunk is empty");
      }
      container.data_offset = payload_offset;
      container.data_size = static_cast<std::size_t>(size);
      have_data = true;
    } else {
      fail(chunk_offset, "unexpected RIFF chunk in a sound payload");
    }
    cursor.seek(payload_offset + padded_size);
  }

  if (!have_fmt) {
    fail(riff_end, "sound payload has no fmt chunk");
  }
  if (!have_dpds) {
    fail(riff_end, "sound payload has no dpds chunk");
  }
  if (!have_data) {
    fail(riff_end, "sound payload has no data chunk");
  }
  return container;
}

}

#include <algorithm>
#include <cctype>
#include <cstring>

#include "fo4/audio/xwma_decoder.hpp"
#include "fo4/core/error.hpp"

namespace fo4::audio {
namespace {

constexpr std::size_t k_riff_header = 12;
constexpr std::size_t k_chunk_header = 8;
constexpr std::size_t k_fmt_min = 16;
constexpr std::size_t k_fmt_extensible = 26;
constexpr std::uint16_t k_format_pcm = 1;
constexpr std::uint16_t k_format_extensible = 0xFFFE;

std::uint16_t u16_at(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint16_t>(std::to_integer<unsigned>(b[at]) |
                                    std::to_integer<unsigned>(b[at + 1])
                                        << 8);
}

std::uint32_t u32_at(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint32_t>(u16_at(b, at)) |
         static_cast<std::uint32_t>(u16_at(b, at + 2)) << 16;
}

bool tag_at(std::span<const std::byte> b, std::size_t at,
            const char (&tag)[5]) {
  return b.size() >= at + 4 && std::memcmp(b.data() + at, tag, 4) == 0;
}

std::string lower_ascii(std::string_view text) {
  std::string out(text);
  for (auto& c : out)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

}

SoundPcm decode_wav(std::span<const std::byte> bytes) {
  if (bytes.size() < k_riff_header || !tag_at(bytes, 0, "RIFF") ||
      !tag_at(bytes, 8, "WAVE")) {
    throw parse_error(0, "sound payload is not a RIFF/WAVE stream");
  }
  std::uint16_t format = 0, channels = 0, bits = 0;
  std::uint32_t rate = 0;
  bool have_fmt = false;
  for (std::size_t pos = k_riff_header;
       pos + k_chunk_header <= bytes.size();) {
    const std::size_t size = u32_at(bytes, pos + 4);
    const std::size_t body = pos + k_chunk_header;
    if (tag_at(bytes, pos, "fmt ") && size >= k_fmt_min &&
        body + k_fmt_min <= bytes.size()) {
      format = u16_at(bytes, body);
      channels = u16_at(bytes, body + 2);
      rate = u32_at(bytes, body + 4);
      bits = u16_at(bytes, body + 14);
      if (format == k_format_extensible && size >= k_fmt_extensible &&
          body + k_fmt_extensible <= bytes.size()) {
        format = u16_at(bytes, body + 24);
      }
      have_fmt = true;
    } else if (tag_at(bytes, pos, "data")) {
      if (!have_fmt)
        throw parse_error(pos,
                          "WAV data chunk comes before its fmt chunk");
      if (size > bytes.size() - body)
        throw parse_error(
            pos + 4, "WAV data chunk runs past the end of the buffer");
      if (format != k_format_pcm)
        throw parse_error(pos, "WAV is not integer PCM");
      if (channels == 0 || rate == 0)
        throw parse_error(pos, "WAV has no channels or no sample rate");
      if (bits != 8 && bits != 16 && bits != 24 && bits != 32)
        throw parse_error(
            pos, "WAV sample width is not 8, 16, 24 or 32 bits");
      const std::size_t stored = bits / 8u;
      const std::size_t frames = size / (stored * channels);
      SoundPcm out;
      out.container = SoundContainerKind::wav;
      out.sample_rate = rate;
      out.channels = channels;
      const auto* source = bytes.data() + body;
      if (bits <= 16) {
        out.bits_per_sample = bits;
        out.pcm.assign(source, source + frames * stored * channels);
      } else {
        out.bits_per_sample = 16;
        out.pcm.resize(frames * channels * 2);
        for (std::size_t i = 0; i < frames * channels; ++i) {
          out.pcm[i * 2] = source[i * stored + stored - 2];
          out.pcm[i * 2 + 1] = source[i * stored + stored - 1];
        }
      }
      return out;
    }
    pos = body + size + (size & 1u);
  }
  throw parse_error(bytes.size(), "WAV has no data chunk");
}

SoundPcm decode_sound(std::span<const std::byte> bytes) {
  SoundContainerKind kind = SoundContainerKind::xwma;
  if (tag_at(bytes, 0, "FUZE")) {
    kind = SoundContainerKind::fuz;
  } else if (tag_at(bytes, 0, "RIFF") && tag_at(bytes, 8, "WAVE")) {
    return decode_wav(bytes);
  } else if (tag_at(bytes, 0, "RIFF") && tag_at(bytes, 8, "XWMA")) {
    kind = SoundContainerKind::xwma;
  } else {
    throw parse_error(0,
                      "sound payload is not a WAV, xWMA or FUZ stream");
  }
  auto decoded = decode_xwma(bytes);
  SoundPcm out;
  out.container = kind;
  out.sample_rate = decoded.sample_rate;
  out.channels = decoded.channels;
  out.bits_per_sample = 16;
  out.bad_packets = decoded.bad_packets;
  out.pcm.resize(decoded.samples.size() * sizeof(std::int16_t));
  if (!out.pcm.empty())
    std::memcpy(out.pcm.data(), decoded.samples.data(), out.pcm.size());
  return out;
}

std::vector<std::string> sound_path_candidates(std::string_view name) {
  std::string text(name);
  std::replace(text.begin(), text.end(), '/', '\\');
  text.erase(0, std::min(text.find_first_not_of('\\'), text.size()));
  if (lower_ascii(text).starts_with("data\\")) text.erase(0, 5);
  const bool has_sound_root = lower_ascii(text).starts_with("sound\\");
  const auto dot = text.find_last_of('.');
  const bool has_ext =
      dot != std::string::npos &&
      text.find_first_of('\\', dot) == std::string::npos;
  const std::string stem = has_ext ? text.substr(0, dot) : text;
  std::vector<std::string> extensions;
  if (has_ext) extensions.push_back(text.substr(dot));
  for (const char* ext : {".wav", ".xwm", ".fuz"}) {
    if (std::find_if(extensions.begin(), extensions.end(),
                     [&](const std::string& e) {
                       return lower_ascii(e) == ext;
                     }) == extensions.end()) {
      extensions.emplace_back(ext);
    }
  }
  if (!has_ext) extensions.emplace(extensions.begin());
  std::vector<std::string> out;
  for (const char* prefix : {"", "sound\\", "sound\\fx\\"}) {
    if (has_sound_root && *prefix != '\0') continue;
    for (const auto& ext : extensions)
      out.push_back(prefix + stem + ext);
  }
  return out;
}

std::optional<SoundAsset> read_sound(
    const archive::AssetResolver& assets, std::string_view name) {
  for (auto& candidate : sound_path_candidates(name)) {
    const auto location = assets.locate(candidate);
    if (!location) continue;
    const auto bytes = assets.read(*location);
    return SoundAsset{std::move(candidate), decode_sound(bytes)};
  }
  return std::nullopt;
}

std::vector<std::byte> encode_wav(const SoundPcm& sound) {
  if (sound.channels == 0 || sound.sample_rate == 0 ||
      (sound.bits_per_sample != 8 && sound.bits_per_sample != 16)) {
    throw parse_error(0, "WAV encoding needs 8 or 16 bit PCM with a channel count and sample rate");
  }
  const auto frame_bytes = static_cast<std::size_t>(sound.channels) * (sound.bits_per_sample / 8u);
  const auto data_size = sound.pcm.size() - sound.pcm.size() % frame_bytes;
  const auto pad = data_size % 2;
  if (data_size + pad > 0xFFFFFFFFu - 36u) {
    throw parse_error(0, "WAV data is too large for a RIFF container");
  }
  std::vector<std::byte> out;
  out.reserve(44 + data_size + pad);
  const auto put_tag = [&](const char* tag) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>(tag[i]));
  };
  const auto put_u16 = [&](std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFu));
    out.push_back(static_cast<std::byte>(value >> 8u));
  };
  const auto put_u32 = [&](std::uint32_t value) {
    put_u16(static_cast<std::uint16_t>(value & 0xFFFFu));
    put_u16(static_cast<std::uint16_t>(value >> 16u));
  };
  put_tag("RIFF");
  put_u32(static_cast<std::uint32_t>(36 + data_size + pad));
  put_tag("WAVE");
  put_tag("fmt ");
  put_u32(16);
  put_u16(1);
  put_u16(sound.channels);
  put_u32(sound.sample_rate);
  put_u32(sound.sample_rate * static_cast<std::uint32_t>(frame_bytes));
  put_u16(static_cast<std::uint16_t>(frame_bytes));
  put_u16(sound.bits_per_sample);
  put_tag("data");
  put_u32(static_cast<std::uint32_t>(data_size));
  out.insert(out.end(), sound.pcm.begin(), sound.pcm.begin() + static_cast<std::ptrdiff_t>(data_size));
  if (pad != 0) out.push_back(std::byte{0});
  return out;
}

}

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>


namespace fo4::audio {
namespace {

constexpr double k_pi = 3.14159265358979323846;
constexpr double k_max_semitones = 48.0;

std::vector<float> hann_window(std::size_t size) {
  std::vector<float> window(size);
  for (std::size_t index = 0; index < size; ++index) {
    const auto phase = 2.0 * k_pi * static_cast<double>(index) /
                       static_cast<double>(size);
    window[index] = static_cast<float>(0.5 - 0.5 * std::cos(phase));
  }
  return window;
}

float sample_at(std::span<const float> samples, double position) {
  if (samples.empty()) return 0.0f;
  if (position <= 0.0) return samples.front();
  if (position >= static_cast<double>(samples.size() - 1))
    return samples.back();
  const auto index = static_cast<std::size_t>(position);
  const auto fraction =
      static_cast<float>(position - static_cast<double>(index));
  const auto next =
      index + 1 < samples.size() ? samples[index + 1] : samples[index];
  return samples[index] + (next - samples[index]) * fraction;
}

std::vector<std::size_t> grain_starts(std::size_t length,
                                      std::size_t window,
                                      std::size_t hop) {
  std::vector<std::size_t> starts;
  for (std::size_t start = 0; start + window <= length; start += hop) {
    starts.push_back(start);
  }
  if (starts.empty()) {
    starts.push_back(0);
  } else if (starts.back() + window < length) {
    starts.push_back(length - window);
  }
  return starts;
}

std::vector<float> time_stretch(std::span<const float> samples,
                                double factor, std::size_t window,
                                std::size_t hop) {
  const auto target = static_cast<std::size_t>(
      std::llround(static_cast<double>(samples.size()) * factor));
  const auto length = std::max(target, window);
  std::vector<float> output(length, 0.0f);
  std::vector<float> weight(length, 0.0f);
  const auto taper = hann_window(window);
  const auto reach = static_cast<long>(window / 8);
  const auto overlap = window - hop;
  for (const auto start : grain_starts(length, window, hop)) {
    const auto nominal = static_cast<double>(start) / factor;
    auto read_start = nominal;
    if (start > 0) {
      double best_score = -std::numeric_limits<double>::infinity();
      for (long offset = -reach; offset <= reach; ++offset) {
        const auto candidate = nominal + static_cast<double>(offset);
        double score = 0.0;
        for (std::size_t index = 0; index < overlap; ++index) {
          score += static_cast<double>(output[start + index]) *
                   sample_at(samples,
                             candidate + static_cast<double>(index));
        }
        if (score > best_score) {
          best_score = score;
          read_start = candidate;
        }
      }
    }
    for (std::size_t index = 0; index < window; ++index) {
      output[start + index] +=
          taper[index] *
          sample_at(samples, read_start + static_cast<double>(index));
      weight[start + index] += taper[index];
    }
  }
  for (std::size_t index = 0; index < length; ++index) {
    if (weight[index] > 1.0e-6f) {
      output[index] /= weight[index];
    }
  }
  std::size_t first = 0;
  while (first < length && weight[first] <= 1.0e-6f) ++first;
  if (first > 0 && first < length)
    std::fill(output.begin(),
              output.begin() + static_cast<std::ptrdiff_t>(first),
              output[first]);
  std::size_t last = length;
  while (last > 0 && weight[last - 1] <= 1.0e-6f) --last;
  if (last > 0 && last < length)
    std::fill(output.begin() + static_cast<std::ptrdiff_t>(last),
              output.end(), output[last - 1]);
  return output;
}

std::vector<float> resample_linear(std::span<const float> samples,
                                   std::size_t length, double factor) {
  std::vector<float> output(length);
  for (std::size_t index = 0; index < length; ++index) {
    output[index] =
        sample_at(samples, static_cast<double>(index) * factor);
  }
  return output;
}

}

std::vector<float> pitch_shift(std::span<const float> samples,
                               const PitchShiftSettings& settings) {
  if (!std::isfinite(settings.semitones) ||
      std::abs(settings.semitones) > k_max_semitones) {
    throw std::invalid_argument(
        "pitch shift semitones is out of range");
  }
  if (settings.window < 16) {
    throw std::invalid_argument(
        "pitch shift window is smaller than the minimum grain");
  }
  if (settings.hop == 0 || settings.hop > settings.window / 2) {
    throw std::invalid_argument(
        "pitch shift hop must be between one and half the window");
  }
  std::vector<float> unchanged{samples.begin(), samples.end()};
  if (samples.empty() || settings.semitones == 0.0) {
    return unchanged;
  }
  auto window = settings.window;
  auto hop = settings.hop;
  if (samples.size() < window) {
    window = samples.size();
    if (window < 16) {
      throw std::invalid_argument(
          "pitch shift input is shorter than the minimum grain");
    }
    hop = std::min(hop, window / 2);
  }
  const auto ratio = std::pow(2.0, settings.semitones / 12.0);
  const auto stretched = time_stretch(samples, ratio, window, hop);
  return resample_linear(stretched, samples.size(), ratio);
}

SoundChunk decode_sound_chunk(std::span<const std::byte> bytes, double start_seconds, double length_seconds) {
  auto sound = decode_sound(bytes);
  const auto frame_bytes = std::max<std::size_t>(static_cast<std::size_t>(sound.channels) * (sound.bits_per_sample / 8u), 1u);
  const auto total_frames = sound.pcm.size() / frame_bytes;
  const double rate = static_cast<double>(sound.sample_rate);
  const auto frames_at = [&](double seconds, std::size_t limit) {
    const double frames = seconds * rate;
    return frames >= static_cast<double>(limit) ? limit : static_cast<std::size_t>(frames);
  };
  const double start = start_seconds > 0.0 ? start_seconds : 0.0;
  const double length = length_seconds > 0.0 ? std::min(length_seconds, 60.0) : 0.0;
  const auto first = frames_at(start, total_frames);
  const auto count = frames_at(length, total_frames - first);
  const double divisor = static_cast<double>(std::max<std::uint32_t>(sound.sample_rate, 1u));

  SoundChunk chunk;
  chunk.sample_rate = sound.sample_rate;
  chunk.channels = sound.channels;
  chunk.start_seconds = static_cast<double>(first) / divisor;
  chunk.seconds = static_cast<double>(count) / divisor;
  chunk.total_seconds = static_cast<double>(total_frames) / divisor;
  chunk.end_of_stream = first + count >= total_frames;
  const auto begin = sound.pcm.begin() + static_cast<std::ptrdiff_t>(first * frame_bytes);
  sound.pcm = std::vector<std::byte>(begin, begin + static_cast<std::ptrdiff_t>(count * frame_bytes));
  chunk.wav = encode_wav(sound);
  return chunk;
}

}
