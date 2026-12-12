#pragma once

#include <LzmaDec.h>
#include <LzmaEnc.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace fo4::binary {

inline constexpr std::size_t kLzmaPropsSize = 5;

namespace lzma_detail {

inline void* allocate(ISzAllocPtr, std::size_t size) {
  return std::malloc(size);
}

inline void release(ISzAllocPtr, void* address) {
  std::free(address);
}

inline constexpr ISzAlloc kAllocator{&allocate, &release};

}  // namespace lzma_detail

inline bool lzma_decode(std::span<const std::byte> props, std::span<const std::byte> stream, std::size_t expected,
                        std::vector<std::byte>& out) {
  if (props.size() != kLzmaPropsSize) {
    return false;
  }
  std::array<Byte, kLzmaPropsSize> header{};
  std::memcpy(header.data(), props.data(), header.size());
  std::uint32_t dictionary = 0;
  for (std::size_t i = 4; i >= 1; --i) dictionary = (dictionary << 8) | header[i];
  // Constraint: no back-reference can reach past the declared output, so a larger dictionary is only a corrupt-input allocation.
  const auto limit = static_cast<std::uint32_t>(std::max<std::size_t>(expected, 1u << 12));
  if (dictionary > limit) {
    for (std::size_t i = 1; i <= 4; ++i) header[i] = static_cast<Byte>(limit >> (8 * (i - 1)));
  }
  CLzmaDec decoder;
  LzmaDec_Construct(&decoder);
  if (LzmaDec_Allocate(&decoder, header.data(), static_cast<unsigned>(header.size()), &lzma_detail::kAllocator) !=
      SZ_OK) {
    return false;
  }
  struct Release {
    CLzmaDec* decoder;
    ~Release() { LzmaDec_Free(decoder, &lzma_detail::kAllocator); }
  } release{&decoder};
  LzmaDec_Init(&decoder);
  std::vector<std::byte> unpacked;
  std::vector<std::byte> chunk(64u * 1024u);
  const auto* in = reinterpret_cast<const Byte*>(stream.data());
  SizeT left = stream.size();
  while (unpacked.size() < expected) {
    SizeT produced = std::min(chunk.size(), expected - unpacked.size());
    SizeT consumed = left;
    ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
    const SRes code = LzmaDec_DecodeToBuf(&decoder, reinterpret_cast<Byte*>(chunk.data()), &produced, in, &consumed,
                                          LZMA_FINISH_ANY, &status);
    if (code != SZ_OK) {
      return false;
    }
    in += consumed;
    left -= consumed;
    unpacked.insert(unpacked.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(produced));
    if (status == LZMA_STATUS_FINISHED_WITH_MARK) {
      break;
    }
    if (status == LZMA_STATUS_NEEDS_MORE_INPUT || (produced == 0 && consumed == 0)) {
      return false;
    }
  }
  out = std::move(unpacked);
  return true;
}

inline bool lzma_encode(std::span<const std::byte> data, std::array<std::byte, kLzmaPropsSize>& props,
                        std::vector<std::byte>& out) {
  CLzmaEncProps settings;
  LzmaEncProps_Init(&settings);
  settings.level = 9;
  settings.dictSize = 1u << 21;
  settings.numThreads = 1;
  settings.reduceSize = data.size();
  std::vector<std::byte> packed(data.size() + data.size() / 3 + 128);
  SizeT packed_length = packed.size();
  std::array<std::byte, kLzmaPropsSize> encoded{};
  SizeT props_length = encoded.size();
  const SRes code =
      LzmaEncode(reinterpret_cast<Byte*>(packed.data()), &packed_length, reinterpret_cast<const Byte*>(data.data()),
                 data.size(), &settings, reinterpret_cast<Byte*>(encoded.data()), &props_length, 1, nullptr,
                 &lzma_detail::kAllocator, &lzma_detail::kAllocator);
  if (code != SZ_OK || props_length != encoded.size()) {
    return false;
  }
  packed.resize(packed_length);
  out = std::move(packed);
  props = encoded;
  return true;
}

}  // namespace fo4::binary
