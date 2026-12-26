#include "fo4/io/binary_file.hpp"
#include "fo4/core/error.hpp"
#include "fo4/io/atomic_write.hpp"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <system_error>
#include "fo4/io/path_alias.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"
#include <stdexcept>
#include "fo4/io/sha256.hpp"
#include <array>
#include <cstddef>
#include <span>
#include <string>

namespace fo4::io {

std::vector<std::byte> read_binary_file(const std::filesystem::path& path) {
  std::error_code error;
  if (std::filesystem::is_directory(path, error)) {
    throw fo4::io_error("cannot read a directory: " + utf8(path));
  }
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    throw fo4::io_error("cannot open file: " + utf8(path));
  }
  const auto end = stream.tellg();
  if (end < 0) {
    throw fo4::io_error("cannot determine file size: " + utf8(path));
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    if (!stream || static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
      throw fo4::io_error("cannot read file: " + utf8(path));
    }
  }
  return bytes;
}

std::optional<std::vector<std::byte>> try_read_binary_file(const std::filesystem::path& path) {
  std::error_code error;
  if (std::filesystem::is_directory(path, error)) {
    return std::nullopt;
  }
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    return std::nullopt;
  }
  const auto end = stream.tellg();
  if (end < 0) {
    return std::nullopt;
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    if (!stream || static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
      return std::nullopt;
    }
  }
  return bytes;
}

std::string read_text_file(const std::filesystem::path& path) {
  const auto bytes = read_binary_file(path);
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

bool file_is_readable(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  return stream.good();
}

bool file_matches_bytes(const std::filesystem::path& path, std::span<const std::byte> expected) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    return false;
  }
  const auto end = stream.tellg();
  if (end < 0 || static_cast<std::uint64_t>(end) != expected.size()) {
    return false;
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> actual(expected.size());
  if (!actual.empty()) {
    stream.read(reinterpret_cast<char*>(actual.data()),
                static_cast<std::streamsize>(actual.size()));
    if (!stream || static_cast<std::size_t>(stream.gcount()) != actual.size()) {
      return false;
    }
  }
  return std::equal(actual.begin(), actual.end(), expected.begin(), expected.end());
}

void backup_existing_file(const std::filesystem::path& target, int max_backups) {
  std::error_code present;
  if (!std::filesystem::is_regular_file(target, present)) {
    return;
  }
  const auto bytes = read_binary_file(target);
  write_rotating_backup(target, bytes, max_backups);
}

}


// --- merged from path_alias.cpp ---
namespace fo4::io {
namespace {

bool resolves_on_disk(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::exists(std::filesystem::symlink_status(path, error));
}

const std::set<std::string>& listing_of(const std::filesystem::path& directory, DirectoryNameCache& cache) {
    const auto key = utf8(directory);
    if (const auto found = cache.folded_names.find(key); found != cache.folded_names.end()) return found->second;
    std::set<std::string> names;
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        names.insert(fo4::text::fold(utf8(it->path().filename())));
    }
    if (error) {
        throw std::runtime_error("could not inspect output directory '" + utf8(directory) + "': " + error.message());
    }
    return cache.folded_names.emplace(key, std::move(names)).first->second;
}

}  // namespace

std::optional<std::filesystem::path> find_aliased_component(
    const std::filesystem::path& root, const std::filesystem::path& destination, DirectoryNameCache& cache,
    const std::function<bool(const std::filesystem::path&)>& resolves) {
    const auto exists = resolves ? resolves : std::function<bool(const std::filesystem::path&)>(resolves_on_disk);
    auto current = root;
    for (const auto& component : destination.lexically_relative(root)) {
        std::error_code error;
        if (!std::filesystem::is_directory(current, error)) return std::nullopt;
        const auto& names = listing_of(current, cache);
        current /= component;
        if (names.contains(fo4::text::fold(utf8(component)))) continue;
        if (exists(current)) return current;
        return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace fo4::io


// --- merged from sha256.cpp ---
namespace fo4::io {
namespace {

constexpr std::array<std::uint32_t, 64> kRound = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

std::uint32_t rotr(std::uint32_t value, int bits) {
    return (value >> bits) | (value << (32 - bits));
}

void compress(std::array<std::uint32_t, 8>& state, const std::uint8_t* block) {
    std::array<std::uint32_t, 64> words{};
    for (std::size_t i = 0; i < 16; ++i) {
        words[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(words[i - 15], 7) ^ rotr(words[i - 15], 18) ^ (words[i - 15] >> 3);
        const std::uint32_t s1 = rotr(words[i - 2], 17) ^ rotr(words[i - 2], 19) ^ (words[i - 2] >> 10);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }
    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const std::uint32_t choose = (e & f) ^ (~e & g);
        const std::uint32_t temp1 = h + s1 + choose + kRound[i] + words[i];
        const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = s0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

}  // namespace

std::string sha256_hex(std::span<const std::byte> data) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.data());
    std::array<std::uint32_t, 8> state = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                          0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    const std::size_t full = data.size() / 64;
    for (std::size_t i = 0; i < full; ++i) {
        compress(state, bytes + i * 64);
    }
    std::array<std::uint8_t, 128> tail{};
    const std::size_t remaining = (data.size() - full * 64) % 64;
    for (std::size_t i = 0; i < remaining; ++i) {
        tail[i] = bytes[full * 64 + i];
    }
    tail[remaining] = 0x80U;
    const std::size_t tailBlocks = remaining + 9 <= 64 ? 1 : 2;
    const std::uint64_t bitLength = static_cast<std::uint64_t>(data.size()) * 8;
    for (std::size_t i = 0; i < 8; ++i) {
        tail[tailBlocks * 64 - 1 - i] = static_cast<std::uint8_t>(bitLength >> (8 * i));
    }
    for (std::size_t block = 0; block < tailBlocks; ++block) compress(state, tail.data() + block * 64);

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (const std::uint32_t word : state) {
        for (int shift = 28; shift >= 0; shift -= 4) {
            out.push_back(kHex[(word >> shift) & 0xFU]);
        }
    }
    return out;
}

}  // namespace fo4::io

