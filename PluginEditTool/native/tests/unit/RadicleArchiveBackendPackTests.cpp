#include "../helpers/ArchiveBackendFixtures.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::vector<std::byte> patterned(std::size_t size, unsigned char seed) {
    std::vector<std::byte> out(size);
    unsigned state = seed * 2654435761u + 1u;
    for (auto& byte : out) {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<std::byte>(state >> 24u);
    }
    return out;
}

fo4ide::archive::ModExportRequest exportRequest(const std::filesystem::path& out) {
    fo4ide::archive::ModExportRequest request;
    request.modName = "MyMod";
    request.outputDir = out;
    request.format = "ba2";
    return request;
}

}

TEST_CASE("ArchiveService::exportMod stores identical files once with shared data and reads them back") {
    ModExportFixture fx;
    const auto same = patterned(4096, 1);
    const auto a = fx.write("Meshes/A.nif", same);
    const auto b = fx.write("Meshes/B.nif", same);

    auto shared = exportRequest(fx.root / "shared");
    shared.assets = {{a, "Meshes\\A.nif"}, {b, "Meshes\\B.nif"}};
    shared.compressionMode = fo4ide::archive::PackCompression::none;
    auto unshared = shared;
    unshared.outputDir = fx.root / "unshared";
    unshared.shareData = false;

    const auto withShare = fx.service.exportMod(shared);
    const auto withoutShare = fx.service.exportMod(unshared);
    REQUIRE(withShare.has_value());
    REQUIRE(withoutShare.has_value());
    CHECK(withShare->at("sharedBytes") == 4096);
    CHECK(withoutShare->at("sharedBytes") == 0);
    CHECK(withoutShare->at("totalBytes").get<std::uint64_t>() - withShare->at("totalBytes").get<std::uint64_t>() == 4096);

    const auto archive = fx.root / "shared" / "MyMod - Main.ba2";
    const auto outA = fx.root / "extracted" / "A.nif";
    const auto outB = fx.root / "extracted" / "B.nif";
    REQUIRE(fx.service.extractFile(archive, "Meshes\\A.nif", outA).has_value());
    REQUIRE(fx.service.extractFile(archive, "Meshes\\B.nif", outB).has_value());
    CHECK(readBytes(outA) == same);
    CHECK(readBytes(outB) == same);
}

TEST_CASE("ArchiveService::exportMod splits an archive at the size cap and refuses an existing part") {
    ModExportFixture fx;
    std::vector<fo4ide::archive::ModExportAsset> assets;
    for (unsigned char i = 0; i < 3; ++i) {
        const auto name = "Meshes/M" + std::to_string(i) + ".nif";
        assets.push_back({fx.write(name, patterned(600000, static_cast<unsigned char>(10 + i))),
                          "Meshes\\M" + std::to_string(i) + ".nif"});
    }
    auto request = exportRequest(fx.root / "split");
    request.assets = assets;
    request.splitMb = 1;
    request.compressionMode = fo4ide::archive::PackCompression::none;
    const auto result = fx.service.exportMod(request);
    REQUIRE(result.has_value());
    CHECK(result->at("writtenFiles").size() == 3);
    std::size_t entries = 0;
    for (const auto* name : {"MyMod - Main.ba2", "MyMod - Main2.ba2", "MyMod - Main3.ba2"}) {
        const auto part = fx.root / "split" / name;
        REQUIRE(std::filesystem::is_regular_file(part));
        CHECK(std::filesystem::file_size(part) <= (1u << 20));
        const auto listed = fx.service.list(part, "", 100, "simple");
        REQUIRE(listed.has_value());
        entries += listed->at("totalCount").get<std::size_t>();
    }
    CHECK(entries == 3);

    auto blocked = request;
    blocked.outputDir = fx.root / "blocked";
    std::filesystem::create_directories(blocked.outputDir);
    std::ofstream(blocked.outputDir / "MyMod - Main2.ba2", std::ios::binary) << "old";
    const auto refused = fx.service.exportMod(blocked);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "ModOutputExists");
    CHECK(readBytes(blocked.outputDir / "MyMod - Main2.ba2") == bytes("old"));
    CHECK_FALSE(std::filesystem::exists(blocked.outputDir / "MyMod - Main.ba2"));
}

TEST_CASE("ArchiveService::exportMod keeps sound files stored under per-type compression") {
    ModExportFixture fx;
    const std::vector<std::byte> zeros(8192, std::byte{0});
    const auto wav = fx.write("Sound/Fx/A.wav", zeros);
    const auto nif = fx.write("Meshes/A.nif", zeros);

    auto perType = exportRequest(fx.root / "per_type");
    perType.assets = {{wav, "Sound\\Fx\\A.wav"}, {nif, "Meshes\\A.nif"}};
    perType.shareData = false;
    auto everything = perType;
    everything.outputDir = fx.root / "all";
    everything.compressionMode = fo4ide::archive::PackCompression::all;

    REQUIRE(fx.service.exportMod(perType).has_value());
    REQUIRE(fx.service.exportMod(everything).has_value());
    const auto typed = fx.service.archiveInfo(fx.root / "per_type" / "MyMod - Main.ba2");
    const auto all = fx.service.archiveInfo(fx.root / "all" / "MyMod - Main.ba2");
    REQUIRE(typed.has_value());
    REQUIRE(all.has_value());
    CHECK(typed->at("storedChunks") == 1);
    CHECK(typed->at("compressedChunks") == 1);
    CHECK(all->at("storedChunks") == 0);
    CHECK(all->at("compressedChunks") == 2);
}

TEST_CASE("ArchiveService reports archive info, finds identical files and edits an archive") {
    ModExportFixture fx;
    const auto same = patterned(2048, 3);
    const auto a = fx.write("Meshes/A.nif", same);
    const auto b = fx.write("Meshes/B.nif", same);
    const auto c = fx.write("Meshes/C.nif", patterned(100, 4));
    auto request = exportRequest(fx.root / "src_archive");
    request.assets = {{a, "Meshes\\A.nif"}, {b, "Meshes\\B.nif"}, {c, "Meshes\\C.nif"}};
    request.shareData = false;
    request.compressionMode = fo4ide::archive::PackCompression::none;
    REQUIRE(fx.service.exportMod(request).has_value());
    const auto archive = fx.root / "src_archive" / "MyMod - Main.ba2";

    const auto info = fx.service.archiveInfo(archive);
    REQUIRE(info.has_value());
    CHECK(info->at("type") == "GNRL");
    CHECK(info->at("version") == 1);
    CHECK(info->at("entryCount") == 3);
    CHECK(info->at("flags").empty());
    CHECK(info->at("sharedChunks") == 0);
    CHECK_FALSE(fx.service.archiveInfo(fx.root / "missing.ba2").has_value());

    const auto identical = fx.service.findIdentical(archive);
    REQUIRE(identical.has_value());
    CHECK(identical->at("groupCount") == 1);
    CHECK(identical->at("wastedBytes") == 2048);
    CHECK(identical->at("groups")[0].at("count") == 2);

    const auto replacement = fx.write("New.nif", "replaced");
    const auto added = fx.write("Added.txt", "added");
    const auto edited = fx.root / "edited" / "MyMod - Edited.ba2";
    const fo4ide::archive::PackOptions options{.shareData = true, .splitMb = 0,
                                               .compression = fo4ide::archive::PackCompression::none};
    const auto result = fx.service.edit(archive,
        {{"Meshes\\A.nif", replacement, false}, {"Meshes\\B.nif", {}, true}, {"Meshes\\New.txt", added, false}},
        edited, options);
    REQUIRE(result.has_value());
    const auto after = fx.service.list(edited, "", 100, "simple");
    REQUIRE(after.has_value());
    CHECK(after->at("totalCount") == 3);
    const auto out = fx.root / "edited_out" / "A.nif";
    REQUIRE(fx.service.extractFile(edited, "Meshes\\A.nif", out).has_value());
    CHECK(readBytes(out) == bytes("replaced"));

    const auto again = fx.service.edit(archive, {{"Meshes\\A.nif", replacement, false}}, edited, options);
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error().type == "ArchiveOutputExists");
    const auto official = fx.service.edit(archive, {{"Meshes\\A.nif", replacement, false}},
                                          fx.root / "Fallout4 - Main.ba2", options, false, true);
    REQUIRE_FALSE(official.has_value());
    CHECK(official.error().type == "ArchiveOutputOfficial");
    const auto missing = fx.service.edit(archive, {{"Meshes\\Nope.nif", {}, true}}, fx.root / "x" / "MyMod - X.ba2", options);
    REQUIRE_FALSE(missing.has_value());
    CHECK_FALSE(std::filesystem::exists(fx.root / "x" / "MyMod - X.ba2"));
}

TEST_CASE("ArchiveService::edit overwriting in place leaves sibling archives untouched") {
    ModExportFixture fx;
    const auto a = fx.write("Meshes/A.nif", patterned(100, 5));
    auto request = exportRequest(fx.root / "mod");
    request.assets = {{a, "Meshes\\A.nif"}};
    REQUIRE(fx.service.exportMod(request).has_value());
    const auto archive = fx.root / "mod" / "MyMod - Main.ba2";
    const auto sibling = fx.root / "mod" / "MyMod - Main2.ba2";
    const auto spaced = fx.root / "mod" / "MyMod - Main 2.ba2";
    { std::ofstream(sibling, std::ios::binary) << "other part"; }
    { std::ofstream(spaced, std::ios::binary) << "unrelated"; }

    const auto replacement = fx.write("New.nif", "replaced");
    const fo4ide::archive::PackOptions options{.shareData = false, .splitMb = 0,
                                               .compression = fo4ide::archive::PackCompression::none};
    const auto result = fx.service.edit(archive, {{"Meshes\\A.nif", replacement, false}}, {}, options, false, true);
    REQUIRE(result.has_value());
    CHECK(readBytes(sibling) == bytes("other part"));
    CHECK(readBytes(spaced) == bytes("unrelated"));
    const auto out = fx.root / "mod_out" / "A.nif";
    REQUIRE(fx.service.extractFile(archive, "Meshes\\A.nif", out).has_value());
    CHECK(readBytes(out) == bytes("replaced"));
}

TEST_CASE("MCP archive_info and archive_find_identical read a BA2 through the real catalog") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "twins.ba2", {
        entry("Meshes\\One.nif", "same payload"), entry("Meshes\\Two.nif", "same payload"), entry("Scripts\\Quest.pex", "other")
    });
    fo4ide::settings::Settings settings;
    settings.mo2InstancePath = root;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::app::test::FakeRunner runner;
    fo4ide::app::test::FakePlatform platform;
    fo4ide::tools::Locator locator(shared, root / "fo4ide");
    fo4ide::archive::RadicleArchiveBackend backend;
    fo4ide::archive::ArchiveService service(runner, locator, backend);
    fo4ide::rpc::Dispatcher rpc;
    REQUIRE(rpc.registerTarget("archive", std::make_shared<fo4ide::app::ArchiveTarget>(service, platform)).has_value());
    fo4ide::mcp::Registry registry;
    REQUIRE(fo4ide::app::registerCatalogTools(registry, rpc, {}, shared, [] { return std::vector<std::filesystem::path>{}; }));

    const auto info = registry.call("archive_info", {{"archive_path", path.string()}});
    REQUIRE_FALSE(info.isError);
    const auto summary = nlohmann::json::parse(info.text);
    CHECK(summary.at("type") == "GNRL");
    CHECK(summary.at("entryCount") == 3);

    const auto twins = registry.call("archive_find_identical", {{"archive_path", path.string()}});
    REQUIRE_FALSE(twins.isError);
    const auto groups = nlohmann::json::parse(twins.text);
    CHECK(groups.at("groupCount") == 1);
    CHECK(groups.at("groups")[0].at("count") == 2);
}

TEST_CASE("Archive RPC Pack takes the native path only when options ask for it") {
    GuardedArchiveFixture fx({});
    std::ofstream(fx.source / "one.bin", std::ios::binary) << "same-bytes";
    std::ofstream(fx.source / "two.bin", std::ios::binary) << "same-bytes";

    const auto legacy = fx.target.invoke("Pack", fx.packArgs(fx.root / "out" / "legacy.ba2", true, false));
    REQUIRE(legacy.has_value());
    CHECK(legacy->get<std::string>().starts_with("RESULT: success"));
    CHECK(fx.runner.calls == 1);

    auto args = fx.packArgs(fx.root / "out" / "native.ba2", true, false);
    args.push_back(false);
    args.push_back(nlohmann::json{{"shareData", true}, {"splitMb", 0}, {"compression", "perType"}}.dump());
    const auto native = fx.target.invoke("Pack", args);
    REQUIRE(native.has_value());
    CHECK(native->get<std::string>().starts_with("Packed 2 file(s)"));
    CHECK(fx.runner.calls == 1);
    const auto info = fx.target.invoke("Info", nlohmann::json::array({(fx.root / "out" / "native.ba2").string()}));
    REQUIRE(info.has_value());
    CHECK(nlohmann::json::parse(info->get<std::string>()).at("sharedChunks") == 1);

    auto plain = fx.packArgs(fx.root / "out" / "plain.ba2", true, false);
    plain.push_back(false);
    plain.push_back(nlohmann::json{{"shareData", false}, {"splitMb", 0}, {"compression", "all"}}.dump());
    REQUIRE(fx.target.invoke("Pack", plain).has_value());
    CHECK(fx.runner.calls == 2);

    auto bad = fx.packArgs(fx.root / "out" / "bad.ba2", true, false);
    bad.push_back(false);
    bad.push_back(nlohmann::json{{"compression", "zip"}}.dump());
    const auto refused = fx.target.invoke("Pack", bad);
    REQUIRE(refused.has_value());
    CHECK(refused->get<std::string>().starts_with("Error:"));
}

TEST_CASE("Pack never sends an uncompressed texture archive to Archive2") {
    GuardedArchiveFixture fx({});
    std::filesystem::create_directories(fx.source / "Textures");
    const auto dds = rgba8Dds();
    std::ofstream(fx.source / "Textures" / "a_d.dds", std::ios::binary)
        .write(reinterpret_cast<const char*>(dds.data()), static_cast<std::streamsize>(dds.size()));

    auto args = fx.packArgs(fx.root / "out" / "tex.ba2", true, false);
    args[2] = "DDS";
    args[4] = false;
    args.push_back(false);
    args.push_back(nlohmann::json{{"shareData", false}, {"splitMb", 0}, {"compression", "none"}}.dump());
    const auto packed = fx.target.invoke("Pack", args);
    REQUIRE(packed.has_value());
    CHECK(packed->get<std::string>().starts_with("Packed 1 file(s)"));
    CHECK(fx.runner.calls == 0);

    auto legacy = fx.packArgs(fx.root / "out" / "legacy.ba2", true, false);
    legacy[2] = "DDS";
    legacy[4] = false;
    const auto native = fx.target.invoke("Pack", legacy);
    REQUIRE(native.has_value());
    CHECK(native->get<std::string>().starts_with("Packed 1 file(s)"));
    CHECK(fx.runner.calls == 0);
}

TEST_CASE("Archive RPC options that omit shareData share data") {
    GuardedArchiveFixture fx({});
    std::ofstream(fx.source / "one.bin", std::ios::binary) << "same-bytes";
    std::ofstream(fx.source / "two.bin", std::ios::binary) << "same-bytes";

    auto args = fx.packArgs(fx.root / "out" / "omitted.ba2", true, false);
    args.push_back(false);
    args.push_back(nlohmann::json{{"splitMb", 0}, {"compression", "perType"}}.dump());
    REQUIRE(fx.target.invoke("Pack", args).has_value());
    const auto info = fx.target.invoke("Info", nlohmann::json::array({(fx.root / "out" / "omitted.ba2").string()}));
    REQUIRE(info.has_value());
    CHECK(nlohmann::json::parse(info->get<std::string>()).at("sharedChunks") == 1);
    CHECK(fx.runner.calls == 0);
}

TEST_CASE("Pack overwrite without split keeps unrelated sibling <stem>N.ba2 (regression: non-split overwrite deleted it)") {
    GuardedArchiveFixture fx({});
    std::ofstream(fx.source / "one.bin", std::ios::binary) << "bytes";
    const auto out = fx.root / "out";
    std::filesystem::create_directories(out);
    std::ofstream(out / "keep1.ba2", std::ios::binary) << "unrelated";

    auto args = fx.packArgs(out / "keep.ba2", true, false);
    args.push_back(true);
    args.push_back(nlohmann::json{{"splitMb", 0}, {"compression", "perType"}}.dump());
    REQUIRE(fx.target.invoke("Pack", args).has_value());
    CHECK(std::filesystem::is_regular_file(out / "keep.ba2"));
    CHECK(std::filesystem::is_regular_file(out / "keep1.ba2"));
}

TEST_CASE("ArchiveService::exportMod overwrite removes stale higher-numbered split parts") {
    ModExportFixture fx;
    std::vector<fo4ide::archive::ModExportAsset> assets;
    for (unsigned char i = 0; i < 3; ++i) {
        assets.push_back({fx.write("Meshes/S" + std::to_string(i) + ".nif", patterned(600000, static_cast<unsigned char>(40 + i))),
                          "Meshes\\S" + std::to_string(i) + ".nif"});
    }
    auto request = exportRequest(fx.root / "stale");
    request.assets = assets;
    request.splitMb = 1;
    request.compressionMode = fo4ide::archive::PackCompression::none;
    REQUIRE(fx.service.exportMod(request).has_value());
    REQUIRE(std::filesystem::exists(fx.root / "stale" / "MyMod - Main3.ba2"));

    request.assets = {assets[0]};
    request.splitMb = 0;
    const auto refused = fx.service.exportMod(request);
    REQUIRE_FALSE(refused.has_value());
    CHECK(std::filesystem::exists(fx.root / "stale" / "MyMod - Main3.ba2"));

    request.overwrite = true;
    REQUIRE(fx.service.exportMod(request).has_value());
    CHECK(std::filesystem::is_regular_file(fx.root / "stale" / "MyMod - Main.ba2"));
    CHECK_FALSE(std::filesystem::exists(fx.root / "stale" / "MyMod - Main2.ba2"));
    CHECK_FALSE(std::filesystem::exists(fx.root / "stale" / "MyMod - Main3.ba2"));
}
