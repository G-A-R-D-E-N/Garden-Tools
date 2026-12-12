#pragma once

#include <fo4ide/archive/ArchiveService.hpp>
#include "../helpers/TempRoot.hpp"
#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/ToolLocator.hpp>
#include <fo4ide/archive/RadicleArchiveBackend.hpp>
#include <fo4ide/app/ArchiveTarget.hpp>
#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/settings/Settings.hpp>

#include "../../apps/fo4ide/McpCatalog.hpp"
#include "../helpers/ServiceTargetFakes.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <fo4/archive/ba2.hpp>
#include <fo4/archive/ba2_texture.hpp>


namespace {


inline std::filesystem::path tempRoot() {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() /
           ("fo4ide_radicle_archive_" + id);
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

inline std::vector<std::byte> bytes(std::string_view text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    REQUIRE(stream.good());
    const auto end = stream.tellg();
    REQUIRE(end >= 0);
    std::vector<std::byte> out(static_cast<std::size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!out.empty()) {
        stream.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        REQUIRE(stream.good());
    }
    return out;
}

inline fo4::archive::Ba2GeneralEntry entry(std::string path, std::string_view payload,
                                    bool compress = false) {
    const auto data = bytes(payload);
    return {
        0x11111111u,
        0x22222222u,
        0x33333333u,
        0u,
        std::move(path),
        {compress ? fo4::archive::make_compressed_ba2_chunk(data)
                  : fo4::archive::make_stored_ba2_chunk(data)}
    };
}

inline std::filesystem::path writeArchive(
    const std::filesystem::path& root,
    std::string_view name,
    std::vector<fo4::archive::Ba2GeneralEntry> entries) {
    fo4::archive::Ba2GeneralArchive archive;
    archive.entries = std::move(entries);
    const auto path = root / std::string(name);
    fo4::archive::write_ba2_general_file(archive, path);
    return path;
}

inline nlohmann::json listArguments(const std::filesystem::path& path,
                             std::string filter = {},
                             std::string mode = "simple") {
    return {
        {"archivePath", path.string()},
        {"filter", std::move(filter)},
        {"limit", 2000},
        {"filterMode", std::move(mode)}
    };
}

inline void appendU32(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFu));
    out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
}

inline std::vector<std::byte> rgba8Dds() {
    std::vector<std::byte> dds;
    for (const unsigned char ch : {'D', 'D', 'S', ' '}) {
        dds.push_back(static_cast<std::byte>(ch));
    }
    appendU32(dds, 124);
    appendU32(dds, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000);
    appendU32(dds, 4);
    appendU32(dds, 4);
    appendU32(dds, 64);
    appendU32(dds, 1);
    appendU32(dds, 1);
    for (int i = 0; i < 11; ++i) appendU32(dds, 0);
    appendU32(dds, 32);
    appendU32(dds, 0x4);
    appendU32(dds, 0x30315844u);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0x1000);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 0);
    appendU32(dds, 28);
    appendU32(dds, 3);
    appendU32(dds, 0);
    appendU32(dds, 1);
    appendU32(dds, 0);
    for (int i = 0; i < 16; ++i) {
        dds.push_back(static_cast<std::byte>(i));
        dds.push_back(static_cast<std::byte>(i + 16));
        dds.push_back(static_cast<std::byte>(i + 32));
        dds.push_back(static_cast<std::byte>(i + 48));
    }
    return dds;
}

inline fo4::archive::Ba2TextureEntry textureEntry(std::string path, std::vector<std::byte> payload,
                                           bool compress = false) {
    fo4::archive::Ba2TextureEntry entry;
    entry.name_hash = 0x11111111u;
    entry.extension_hash = 0x00736464u;
    entry.directory_hash = 0x22222222u;
    entry.path = std::move(path);
    entry.texture = {4, 4, 1, 28, 0, 8};
    entry.chunks.push_back(compress ? fo4::archive::make_compressed_ba2_texture_chunk(payload)
                                    : fo4::archive::make_stored_ba2_texture_chunk(payload));
    return entry;
}

inline std::filesystem::path writeTextureArchive(
    const std::filesystem::path& root,
    std::string_view name,
    std::vector<fo4::archive::Ba2TextureEntry> entries) {
    fo4::archive::Ba2TextureArchive archive;
    archive.version = 8;
    archive.entries = std::move(entries);
    const auto path = root / std::string(name);
    fo4::archive::write_ba2_texture_file(archive, path);
    return path;
}


struct PackRunner final : fo4ide::process::Runner {
    int exitCode{0};
    std::string payload;
    int calls{0};
    std::filesystem::path staged;

    fo4ide::Result<fo4ide::process::Output> run(const fo4ide::process::Request& request) override {
        ++calls;
        for (const auto& argument : request.arguments) {
            if (argument.starts_with("-c=")) staged = argument.substr(3);
        }
        if (!payload.empty() && !staged.empty()) {
            std::ofstream(staged, std::ios::binary) << payload;
        }
        return fo4ide::process::Output{true, false, exitCode, {}, {}};
    }
};


struct GuardedArchiveFixture {
    std::filesystem::path root = tempRoot();
    Cleanup cleanup{root};
    std::filesystem::path gameData = root / "Fallout 4" / "Data";
    std::filesystem::path source = root / "src";
    std::filesystem::path archive;
    fo4ide::settings::SharedSettings shared;
    fo4ide::tools::Locator locator;
    fo4ide::archive::RadicleArchiveBackend backend;
    PackRunner runner;
    fo4ide::app::test::FakePlatform platform;
    fo4ide::archive::ArchiveService service;
    fo4ide::app::ArchiveTarget target;

    static fo4ide::settings::Settings makeSettings(const std::filesystem::path& root) {
        fo4ide::settings::Settings settings;
        settings.fallout4Path = root / "Fallout 4";
        settings.archive2Path = root / "Archive2.exe";
        return settings;
    }

    explicit GuardedArchiveFixture(std::vector<std::string> processes)
        : shared(makeSettings(root)),
          locator(shared, root / "fo4ide.exe"),
          service(runner, locator, backend),
          target(service, platform) {
        std::filesystem::create_directories(gameData);
        std::filesystem::create_directories(source);
        std::ofstream(root / "Archive2.exe", std::ios::binary) << "stub";
        archive = writeArchive(root, "input.ba2", {entry("A.txt", "from archive")});
        runner.payload = "new-archive";
        service.setRunningProcessProbe([processes = std::move(processes)] { return processes; });
    }

    nlohmann::json packArgs(const std::filesystem::path& output, bool withOverride, bool overrideValue) const {
        auto args = nlohmann::json::array({nlohmann::json::array({source.string()}).dump(),
                                           output.string(), "General", root.string(), true});
        if (withOverride) args.push_back(overrideValue);
        return args;
    }
};


inline fo4ide::settings::Settings modExportSettings(const std::filesystem::path& root) {
    fo4ide::settings::Settings settings;
    settings.mo2InstancePath = root;
    return settings;
}

struct ModExportFixture {
    std::filesystem::path root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::settings::Settings settings = modExportSettings(root);
    fo4ide::settings::SharedSettings shared{settings};
    fo4ide::app::test::FakeRunner runner;
    fo4ide::tools::Locator locator{shared, root / "fo4ide"};
    fo4ide::archive::RadicleArchiveBackend backend;
    fo4ide::archive::ArchiveService service{runner, locator, backend};

    std::filesystem::path write(const std::filesystem::path& relative, const std::vector<std::byte>& data) const {
        const auto path = root / "src" / relative;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return path;
    }

    std::filesystem::path write(const std::filesystem::path& relative, std::string_view text) const {
        return write(relative, bytes(text));
    }
};

}
