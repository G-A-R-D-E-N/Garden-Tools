#include "fo4/video/bink2.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

namespace fo4::video {
namespace {

constexpr std::array<std::uint32_t, 25> kCriticalFreqs = {
    100u,  200u,  300u,  400u,  510u,  630u,  770u,  920u,  1080u,
    1270u, 1480u, 1720u, 2000u, 2320u, 2700u, 3150u, 3700u, 4400u,
    5300u, 6400u, 7700u, 9500u, 12000u, 15500u, 24500u,
};

constexpr std::array<std::uint32_t, 16> kRleLengthTab = {
    2u, 3u, 4u, 5u, 6u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 32u, 64u,
};

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kQuantLogStep = 0.15289164787221953823;
constexpr std::uint32_t kMaxReportedPacketBytes = 64u * 1024u * 1024u;

std::uint32_t read_u32_le_u8(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
  return static_cast<std::uint32_t>(bytes[offset]) |
         (static_cast<std::uint32_t>(bytes[offset + 1u]) << 8u) |
         (static_cast<std::uint32_t>(bytes[offset + 2u]) << 16u) |
         (static_cast<std::uint32_t>(bytes[offset + 3u]) << 24u);
}

std::int16_t clamp_pcm16(float value) noexcept {
  if (!std::isfinite(value)) {
    return 0;
  }
  const float rounded = std::nearbyint(value);
  if (rounded <= -32768.0f) {
    return -32768;
  }
  if (rounded >= 32767.0f) {
    return 32767;
  }
  return static_cast<std::int16_t>(rounded);
}

void fft_inplace(std::span<std::complex<double>> data, bool inverse) {
  const std::size_t n = data.size();
  for (std::size_t i = 1, j = 0; i < n; ++i) {
    std::size_t bit = n >> 1u;
    for (; (j & bit) != 0u; bit >>= 1u) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      std::swap(data[i], data[j]);
    }
  }

  for (std::size_t len = 2; len <= n; len <<= 1u) {
    const double angle = (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len);
    const std::complex<double> wlen(std::cos(angle), std::sin(angle));
    const std::size_t half = len >> 1u;
    for (std::size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (std::size_t j = 0; j < half; ++j) {
        const std::complex<double> u = data[i + j];
        const std::complex<double> v = data[i + j + half] * w;
        data[i + j] = u + v;
        data[i + j + half] = u - v;
        w *= wlen;
      }
    }
  }
}

}

Bink2AudioDecoder::Bink2AudioDecoder(std::uint32_t sample_rate,
                                     std::uint16_t channels,
                                     bool use_dct)
    : sample_rate_(sample_rate), channels_(channels), use_dct_(use_dct) {
  if (sample_rate == 0u) {
    throw std::invalid_argument("sample_rate must be non-zero");
  }
  if (channels != 1u && channels != 2u) {
    throw std::invalid_argument("channels must be 1 or 2");
  }

  std::uint32_t effective_rate = sample_rate;
  if (use_dct_) {
    transform_channels_ = channels_;
  } else {
    transform_channels_ = 1u;
    effective_rate = sample_rate * static_cast<std::uint32_t>(channels_);
  }

  unsigned int frame_len_bits = 11u;
  if (effective_rate < 22050u) {
    frame_len_bits = 9u;
  } else if (effective_rate < 44100u) {
    frame_len_bits = 10u;
  }

  frame_len_ = 1u << frame_len_bits;
  overlap_len_ = frame_len_ / 16u;
  block_size_ = (frame_len_ - overlap_len_) * static_cast<std::uint32_t>(transform_channels_);

  const std::uint32_t sample_rate_half = (effective_rate + 1u) / 2u;
  num_bands_ = 1u;
  for (; num_bands_ < static_cast<std::uint32_t>(kCriticalFreqs.size()); ++num_bands_) {
    if (sample_rate_half <= kCriticalFreqs[num_bands_ - 1u]) {
      break;
    }
  }

  bands_.resize(static_cast<std::size_t>(num_bands_) + 1u);
  bands_[0] = 2u;
  for (std::uint32_t i = 1u; i < num_bands_; ++i) {
    const std::uint64_t scaled =
        (static_cast<std::uint64_t>(kCriticalFreqs[i - 1u]) * (frame_len_ / 2u)) / sample_rate_half;
    const std::uint32_t boundary = static_cast<std::uint32_t>(scaled * 2u);
    bands_[i] = std::clamp(boundary, bands_[i - 1u], frame_len_);
  }
  bands_[num_bands_] = frame_len_;

  if (use_dct_) {
    root_ = 2.0 / std::sqrt(static_cast<double>(frame_len_));
  } else {
    root_ = 1.0 / std::sqrt(static_cast<double>(frame_len_));
  }

  quant_table_.resize(96u);
  for (std::size_t i = 0; i < quant_table_.size(); ++i) {
    quant_table_[i] = static_cast<float>(std::exp(static_cast<double>(i) * kQuantLogStep));
  }

  previous_.assign(transform_channels_, std::vector<float>(overlap_len_, 0.0f));
  coeffs_.assign(frame_len_, 0.0f);
  quant_.assign(num_bands_, 0.0f);
  channel_pcm_.assign(transform_channels_, std::vector<float>(frame_len_ - overlap_len_, 0.0f));
}

void Bink2AudioDecoder::reset() noexcept {
  first_ = true;
  for (auto& prev : previous_) {
    std::fill(prev.begin(), prev.end(), 0.0f);
  }
}

bool Bink2AudioDecoder::read_float(BitReader& reader, float& out) const noexcept {
  std::uint32_t power = 0u;
  std::uint32_t mantissa = 0u;
  std::uint32_t sign = 0u;
  if (!reader.read_bits(5, power) || !reader.read_bits(23, mantissa) || !reader.read_bit(sign)) {
    out = 0.0f;
    return false;
  }
  float value = std::ldexp(static_cast<float>(mantissa), static_cast<int>(power) - 23);
  if (sign != 0u) {
    value = -value;
  }
  out = value;
  return true;
}

void Bink2AudioDecoder::inverse_dct_iii(std::span<float> coeffs) const {
  const std::size_t n = coeffs.size();
  std::vector<std::complex<double>> spectrum(n);
  spectrum[0] = std::complex<double>(0.5 * static_cast<double>(coeffs[0]), 0.0);
  for (std::size_t k = 1; k < n; ++k) {
    const double angle = kPi * static_cast<double>(k) / (2.0 * static_cast<double>(n));
    const double c = static_cast<double>(coeffs[k]);
    spectrum[k] = std::complex<double>(c * std::cos(angle), c * std::sin(angle));
  }

  fft_inplace(spectrum, true);

  const std::size_t half = n / 2u;
  for (std::size_t r = 0; r < half; ++r) {
    coeffs[2u * r] = static_cast<float>(spectrum[r].real());
  }
  for (std::size_t r = half; r < n; ++r) {
    coeffs[2u * n - 1u - 2u * r] = static_cast<float>(spectrum[r].real());
  }
}

void Bink2AudioDecoder::inverse_rdft(std::span<float> coeffs) const {
  const std::size_t n = coeffs.size();
  const std::size_t half = n / 2u;
  std::vector<std::complex<double>> spectrum(n);
  spectrum[0] = std::complex<double>(static_cast<double>(coeffs[0]), 0.0);
  spectrum[half] = std::complex<double>(static_cast<double>(coeffs[1]), 0.0);
  for (std::size_t k = 1; k < half; ++k) {
    const double re = static_cast<double>(coeffs[2u * k]);
    const double im = static_cast<double>(coeffs[2u * k + 1u]);
    spectrum[k] = std::complex<double>(re, im);
    spectrum[n - k] = std::complex<double>(re, -im);
  }

  fft_inplace(spectrum, true);

  const double scale = 0.5;
  for (std::size_t i = 0; i < n; ++i) {
    coeffs[i] = static_cast<float>(spectrum[i].real() * scale);
  }
}

bool Bink2AudioDecoder::decode_block(BitReader& reader, std::vector<std::int16_t>& out_pcm) {
  if (use_dct_) {
    std::uint32_t skip = 0u;
    if (!reader.read_bits(2, skip)) {
      return false;
    }
  }

  const std::size_t out_samples_per_ch = frame_len_ - overlap_len_;

  for (std::uint16_t ch = 0u; ch < transform_channels_; ++ch) {
    float c0 = 0.0f;
    float c1 = 0.0f;
    if (!read_float(reader, c0) || !read_float(reader, c1)) {
      return false;
    }
    coeffs_[0] = static_cast<float>(static_cast<double>(c0) * root_);
    coeffs_[1] = static_cast<float>(static_cast<double>(c1) * root_);

    for (std::uint32_t b = 0u; b < num_bands_; ++b) {
      std::uint32_t v = 0u;
      if (!reader.read_bits(8, v)) {
        return false;
      }
      const std::size_t idx = static_cast<std::size_t>((std::min)(v, 95u));
      quant_[b] = static_cast<float>(static_cast<double>(quant_table_[idx]) * root_);
    }

    std::uint32_t k = 0u;
    float q = 0.0f;
    std::uint32_t i = 2u;
    while (i < frame_len_) {
      std::uint32_t is_rle = 0u;
      if (!reader.read_bit(is_rle)) {
        return false;
      }
      std::uint32_t j = 0u;
      if (is_rle != 0u) {
        std::uint32_t rle_idx = 0u;
        if (!reader.read_bits(4, rle_idx)) {
          return false;
        }
        j = i + kRleLengthTab[rle_idx] * 8u;
      } else {
        j = i + 8u;
      }
      if (j > frame_len_) {
        j = frame_len_;
      }

      std::uint32_t width = 0u;
      if (!reader.read_bits(4, width)) {
        return false;
      }
      if (width == 0u) {
        std::fill(coeffs_.begin() + static_cast<std::ptrdiff_t>(i),
                  coeffs_.begin() + static_cast<std::ptrdiff_t>(j),
                  0.0f);
        i = j;
        while (k < num_bands_ && bands_[k] < i) {
          q = quant_[k++];
        }
      } else {
        while (i < j) {
          while (k < num_bands_ && bands_[k] <= i) {
            q = quant_[k++];
          }
          std::uint32_t coeff = 0u;
          if (!reader.read_bits(static_cast<int>(width), coeff)) {
            return false;
          }
          if (coeff != 0u) {
            std::uint32_t sign = 0u;
            if (!reader.read_bit(sign)) {
              return false;
            }
            const float mag = q * static_cast<float>(coeff);
            coeffs_[i] = sign != 0u ? -mag : mag;
          } else {
            coeffs_[i] = 0.0f;
          }
          ++i;
        }
      }
    }

    if (use_dct_) {
      coeffs_[0] /= 0.5f;
      inverse_dct_iii(coeffs_);
    } else {
      inverse_rdft(coeffs_);
    }

    auto& dst = channel_pcm_[ch];
    auto& prev = previous_[ch];
    if (!first_) {
      const float inv_overlap = 1.0f / static_cast<float>(overlap_len_);
      for (std::uint32_t s = 0u; s < overlap_len_; ++s) {
        const float w_prev = static_cast<float>(overlap_len_ - s) * inv_overlap;
        const float w_curr = static_cast<float>(s) * inv_overlap;
        dst[s] = prev[s] * w_prev + coeffs_[s] * w_curr;
      }
    } else {
      std::copy_n(coeffs_.begin(), overlap_len_, dst.begin());
    }
    std::copy(coeffs_.begin() + static_cast<std::ptrdiff_t>(overlap_len_),
              coeffs_.begin() + static_cast<std::ptrdiff_t>(out_samples_per_ch),
              dst.begin() + static_cast<std::ptrdiff_t>(overlap_len_));
    std::copy_n(coeffs_.begin() + static_cast<std::ptrdiff_t>(out_samples_per_ch),
                overlap_len_,
                prev.begin());
  }

  reader.align_32();
  first_ = false;

  if (transform_channels_ == 1u) {
    const auto& mono = channel_pcm_[0];
    for (std::size_t s = 0; s < out_samples_per_ch; ++s) {
      out_pcm.push_back(clamp_pcm16(mono[s]));
    }
  } else {
    const auto& left = channel_pcm_[0];
    const auto& right = channel_pcm_[1];
    for (std::size_t s = 0; s < out_samples_per_ch; ++s) {
      out_pcm.push_back(clamp_pcm16(left[s]));
      out_pcm.push_back(clamp_pcm16(right[s]));
    }
  }
  return true;
}

bool Bink2AudioDecoder::decode_packet(std::span<const std::uint8_t> packet,
                                      std::vector<std::int16_t>& out_pcm) {
  out_pcm.clear();
  if (packet.empty()) {
    return true;
  }
  if (packet.size() < 4u) {
    return false;
  }

  const std::uint32_t reported_bytes = read_u32_le_u8(packet, 0u);
  if (reported_bytes > kMaxReportedPacketBytes) {
    return false;
  }
  const std::size_t frame_sample_align = static_cast<std::size_t>(channels_) * 2u;
  if ((reported_bytes % frame_sample_align) != 0u) {
    return false;
  }
  if (reported_bytes == 0u) {
    return true;
  }

  const std::size_t target_samples = static_cast<std::size_t>(reported_bytes) / 2u;
  out_pcm.reserve(target_samples);

  const bool saved_first = first_;
  const auto saved_previous = previous_;
  auto rollback = [&]() {
    first_ = saved_first;
    previous_ = saved_previous;
    out_pcm.clear();
  };

  BitReader reader(packet.subspan(4u));
  while (out_pcm.size() < target_samples && reader.bits_remaining() >= 32u) {
    if (!decode_block(reader, out_pcm)) {
      rollback();
      return false;
    }
  }

  if (out_pcm.size() < target_samples) {
    rollback();
    return false;
  }

  if (out_pcm.size() > target_samples) {
    out_pcm.resize(target_samples);
  }
  return true;
}

bool Bink2AudioDecoder::decode_packet(std::span<const std::byte> packet,
                                      std::vector<std::int16_t>& out_pcm) {
  const auto bytes = std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(packet.data()), packet.size());
  return decode_packet(bytes, out_pcm);
}

}
