#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/ba2.hpp>
#include <fo4/archive/ba2_texture.hpp>

namespace fo4ide_test {

inline void appendU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 24u) & 0xFFu));
}

inline std::vector<std::uint8_t> rgba8Dds() {
    constexpr std::uint32_t kDdsHeaderSize = 124;
    constexpr std::uint32_t kHeaderFlags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000;
    constexpr std::uint32_t kSide = 4;
    constexpr std::uint32_t kPitch = 64;
    constexpr std::uint32_t kPixelFormatSize = 32;
    constexpr std::uint32_t kFourCcFlag = 0x4;
    constexpr std::uint32_t kDx10FourCc = 0x30315844u;
    constexpr std::uint32_t kTextureCaps = 0x1000;
    constexpr std::uint32_t kDxgiR8G8B8A8Unorm = 28;
    constexpr std::uint32_t kTexture2d = 3;
    std::vector<std::uint8_t> dds{'D', 'D', 'S', ' '};
    for (const auto value : {kDdsHeaderSize, kHeaderFlags, kSide, kSide, kPitch, 1u, 1u}) {
        appendU32(dds, value);
    }
    for (int i = 0; i < 11; ++i) appendU32(dds, 0);
    for (const auto value : {kPixelFormatSize, kFourCcFlag, kDx10FourCc, 0u, 0u, 0u, 0u, 0u,
                             kTextureCaps, 0u, 0u, 0u, 0u}) {
        appendU32(dds, value);
    }
    for (const auto value : {kDxgiR8G8B8A8Unorm, kTexture2d, 0u, 1u, 0u}) {
        appendU32(dds, value);
    }
    for (int i = 0; i < 16; ++i) {
        dds.push_back(static_cast<std::uint8_t>(i));
        dds.push_back(static_cast<std::uint8_t>(i + 16));
        dds.push_back(static_cast<std::uint8_t>(i + 32));
        dds.push_back(static_cast<std::uint8_t>(i + 48));
    }
    return dds;
}

inline std::vector<std::uint8_t> readFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(stream),
                                     std::istreambuf_iterator<char>());
}

inline void writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

inline void writeBa2TextureArchive(const std::filesystem::path& path,
                                   std::vector<fo4::archive::Ba2TextureEntry> entries) {
    fo4::archive::Ba2TextureArchive archive;
    archive.version = 8;
    archive.entries = std::move(entries);
    fo4::archive::write_ba2_texture_file(archive, path);
}

inline std::vector<std::byte> asBytes(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::byte> out(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        out[i] = static_cast<std::byte>(bytes[i]);
    }
    return out;
}

inline fo4::archive::Ba2TextureEntry textureEntry(std::string path,
                                                  const std::vector<std::uint8_t>& payload) {
    fo4::archive::Ba2TextureEntry entry;
    entry.name_hash = 0x11111111u;
    entry.extension_hash = 0x00736464u;
    entry.directory_hash = 0x22222222u;
    entry.path = std::move(path);
    entry.texture = {4, 4, 1, 28, 0, 8};
    entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(asBytes(payload)));
    return entry;
}

}  // namespace fo4ide_test
