#include <fo4ide/archive/ArchiveService.hpp>
#include "../helpers/TempRoot.hpp"
#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/ToolLocator.hpp>
#include <fo4ide/archive/RadicleArchiveBackend.hpp>
#include <fo4ide/app/ArchiveTarget.hpp>
#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/settings/Settings.hpp>

#include "../../apps/fo4ide/McpCatalog.hpp"
#include "../helpers/ArchiveBackendFixtures.hpp"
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
#include <fo4/text/encoding.hpp>

TEST_CASE("Radicle archive backend lists GNRL entries using the existing UI contract") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "test.ba2", {
        entry("Meshes\\Weapons\\One.nif", "mesh"),
        entry("Scripts\\Quest.pex", std::string(2048, 'A'), true),
        entry("Textures\\Ignored.dds", "texture")
    });

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("list", listArguments(path, "scripts"));
    REQUIRE(result.has_value());
    CHECK(result->at("archiveName") == "test.ba2");
    CHECK(result->at("totalCount") == 3);
    CHECK(result->at("shownCount") == 1);
    CHECK_FALSE(result->at("truncated").get<bool>());
    REQUIRE(result->at("entries").size() == 1);
    CHECK(result->at("entries")[0].at("path") == "Scripts\\Quest.pex");
    CHECK(result->at("entries")[0].at("size") == 2048);
}

TEST_CASE("Null archive backend is genuinely unavailable") {
    fo4ide::archive::NullArchiveBackend backend;
    CHECK_FALSE(backend.available());
    const auto result = backend.invoke("list", nlohmann::json::array());
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveBackendUnavailable");
}

TEST_CASE("Radicle archive backend extracts selected entries under the chosen root") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "extract.ba2", {
        entry("Meshes\\Sub\\Thing.nif", "mesh payload"),
        entry("Scripts\\Quest.pex", "script payload")
    });
    const auto output = root / "out";

    fo4ide::archive::RadicleArchiveBackend backend;
    const nlohmann::json args{
        {"archivePath", path.string()},
        {"innerPaths", nlohmann::json::array({"Meshes\\Sub\\Thing.nif", "Scripts\\Quest.pex"})},
        {"outputDirectory", output.string()}
    };
    const auto result = backend.invoke("extractSelected", args);
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("Extracted 2"));
    CHECK(readBytes(output / "Meshes" / "Sub" / "Thing.nif") == bytes("mesh payload"));
    CHECK(readBytes(output / "Scripts" / "Quest.pex") == bytes("script payload"));
}

TEST_CASE("Radicle archive backend extracts into a non-ANSI output folder") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "extract.ba2", {entry("Meshes\\Thing.nif", "mesh payload")});
    const auto output = root / std::filesystem::path(std::u16string{0x041C, 0x043E, 0x0434, 0x044B});
    const auto text = output.u8string();

    fo4ide::archive::RadicleArchiveBackend backend;
    const nlohmann::json args{
        {"archivePath", path.string()},
        {"innerPaths", nlohmann::json::array({"Meshes\\Thing.nif"})},
        {"outputDirectory", std::string(text.begin(), text.end())}
    };
    const auto result = backend.invoke("extractSelected", args);
    REQUIRE(result.has_value());
    CHECK(readBytes(output / "Meshes" / "Thing.nif") == bytes("mesh payload"));
}

// Detects: guarded bulk extraction must reject protected filenames before writing any archive entry.
TEST_CASE("Radicle archive backend guards bulk extraction names without changing desktop extraction") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "protected.ba2", {
        entry("safe\\good.txt", "good"),
        entry("bin\\Payload.EXE", "executable"),
        entry("ModOrganizer.ini", "settings")
    });
    fo4ide::archive::RadicleArchiveBackend backend;
    for (const auto& operation : {"extractSelected", "extractAll"}) {
        for (const auto& protectedName : {"bin\\Payload.EXE", "ModOrganizer.ini"}) {
            const auto output = root / operation / protectedName;
            nlohmann::json args{
                {"archivePath", path.string()},
                {"outputDirectory", output.string()},
                {"innerPaths", nlohmann::json::array({"safe\\good.txt", protectedName})},
                {"filter", operation == std::string_view{"extractAll"} ? protectedName : ""},
                {"limit", 5000}, {"filterMode", "simple"},
                {"protectNames", true}
            };
            const auto result = backend.invoke(operation, args);
            REQUIRE_FALSE(result.has_value());
            CHECK_FALSE(std::filesystem::exists(output / "safe" / "good.txt"));
        }
    }
    const auto output = root / "desktop";
    const auto result = backend.invoke("extractSelected", {
        {"archivePath", path.string()}, {"outputDirectory", output.string()},
        {"innerPaths", nlohmann::json::array({"bin\\Payload.EXE"})}
    });
    REQUIRE(result.has_value());
    CHECK(readBytes(output / "bin" / "Payload.EXE") == bytes("executable"));
}

// Detects: MCP bulk extraction must enforce protected names through the real catalog and archive backend.
TEST_CASE("MCP archive extraction refuses protected entries and accepts safe entries") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "mcp.ba2", {
        entry("safe\\good.txt", "good"), entry("bin\\Payload.EXE", "executable"),
        entry("ModOrganizer.ini", "settings")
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
    for (const auto& name : {"bin\\Payload.EXE", "ModOrganizer.ini"}) {
        const auto selected = root / "selected";
        const auto denied = registry.call("archive_extract_selected", {
            {"archive_path", path.string()}, {"out_dir", selected.string()},
            {"inner_paths_json", nlohmann::json::array({"safe\\good.txt", name}).dump()}
        });
        CHECK(denied.isError);
        CHECK_FALSE(std::filesystem::exists(selected / "safe" / "good.txt"));
        const auto all = root / "all";
        const auto deniedAll = registry.call("archive_extract_all", {
            {"archive_path", path.string()}, {"out_dir", all.string()}, {"filter", name}
        });
        CHECK(deniedAll.isError);
        const auto protectedPath = std::string_view{name} == "ModOrganizer.ini"
            ? all / "ModOrganizer.ini" : all / "bin" / "Payload.EXE";
        CHECK_FALSE(std::filesystem::exists(protectedPath));
    }
    const auto safe = root / "safe-output";
    const auto accepted = registry.call("archive_extract_selected", {
        {"archive_path", path.string()}, {"out_dir", safe.string()},
        {"inner_paths_json", nlohmann::json::array({"safe\\good.txt"}).dump()}
    });
    REQUIRE_FALSE(accepted.isError);
    CHECK(readBytes(safe / "safe" / "good.txt") == bytes("good"));
    const auto safeAll = root / "safe-all";
    const auto acceptedAll = registry.call("archive_extract_all", {
        {"archive_path", path.string()}, {"out_dir", safeAll.string()}, {"filter", "good.txt"}
    });
    REQUIRE_FALSE(acceptedAll.isError);
    CHECK(readBytes(safeAll / "safe" / "good.txt") == bytes("good"));
    const auto unfiltered = root / "all-unfiltered";
    const auto rejectedAll = registry.call("archive_extract_all", {
        {"archive_path", path.string()}, {"out_dir", unfiltered.string()}
    });
    CHECK(rejectedAll.isError);
    CHECK_FALSE(std::filesystem::exists(unfiltered / "safe" / "good.txt"));
}

TEST_CASE("Radicle archive backend rejects traversal before writing extraction output") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "unsafe.ba2", {
        entry("..\\escape.txt", "escape"),
        entry("safe\\good.txt", "good")
    });
    const auto output = root / "out";

    fo4ide::archive::RadicleArchiveBackend backend;
    const nlohmann::json args{
        {"archivePath", path.string()},
        {"outputDirectory", output.string()},
        {"filter", ""},
        {"limit", 5000},
        {"filterMode", "simple"}
    };
    const auto result = backend.invoke("extractAll", args);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveRequestInvalid");
    CHECK_FALSE(std::filesystem::exists(root / "escape.txt"));
    CHECK_FALSE(std::filesystem::exists(output / "safe" / "good.txt"));
}

#if !defined(_WIN32)
TEST_CASE("Radicle archive backend refuses to write through a symlinked output path") {
    namespace fs = std::filesystem;
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "link.ba2", {entry("A.txt", "payload")});

    // The extraction target is a symlink to an innocent file elsewhere; the
    // backend must refuse instead of following it.
    const auto victim = root / "victim.txt";
    std::ofstream victimStream(victim, std::ios::binary);
    victimStream << "innocent";
    victimStream.close();
    const auto output = root / "out";
    fs::create_directories(output);
    const auto linkPath = output / "A.txt";
    fs::create_symlink(victim, linkPath);

    fo4ide::archive::RadicleArchiveBackend backend;
    const nlohmann::json args{
        {"archivePath", path.string()},
        {"innerPath", "A.txt"},
        {"outputPath", linkPath.string()}
    };
    const auto result = backend.invoke("extractFile", args);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveRequestInvalid");
    // The symlink must survive untouched and the victim file unharmed.
    REQUIRE(fs::is_symlink(linkPath));
    CHECK(readBytes(victim) == bytes("innocent"));
}
#endif

TEST_CASE("Radicle archive backend reports invalid regex filters") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "regex.ba2", {entry("A.txt", "one")});

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("list", listArguments(path, "[", "regex"));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveFilterInvalid");
}

TEST_CASE("Radicle archive backend compares content rather than only names and sizes") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto a = writeArchive(root, "a.ba2", {
        entry("Same.txt", "same"),
        entry("Changed.txt", "aaaa"),
        entry("Removed.txt", "removed")
    });
    const auto b = writeArchive(root, "b.ba2", {
        entry("same.TXT", "same"),
        entry("Changed.txt", "bbbb"),
        entry("Added.txt", "added")
    });

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("compare", {
        {"archiveA", a.string()},
        {"archiveB", b.string()}
    });
    REQUIRE(result.has_value());
    CHECK(result->at("identicalCount") == 1);
    CHECK(result->at("added") == nlohmann::json::array({"Added.txt"}));
    CHECK(result->at("removed") == nlohmann::json::array({"Removed.txt"}));
    CHECK(result->at("changed") == nlohmann::json::array({"Changed.txt"}));
}

TEST_CASE("Radicle archive backend lists DX10 texture entries using the existing UI contract") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeTextureArchive(root, "textures.ba2", {
        textureEntry("Textures\\Armor\\Preview.dds", bytes("dds-payload")),
        textureEntry("Textures\\Armor\\Iron.dds", bytes("iron-payload"), true)
    });

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("list", listArguments(path, "iron"));
    REQUIRE(result.has_value());
    CHECK(result->at("archiveName") == "textures.ba2");
    CHECK(result->at("totalCount") == 2);
    CHECK(result->at("shownCount") == 1);
    REQUIRE(result->at("entries").size() == 1);
    CHECK(result->at("entries")[0].at("path") == "Textures\\Armor\\Iron.dds");
    CHECK(result->at("entries")[0].at("size") == 12);
}

TEST_CASE("Radicle archive backend extracts a compressed DX10 texture entry") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const std::string payload(4096, 'Q');
    const auto path = writeTextureArchive(root, "extract.ba2", {
        textureEntry("Textures\\Armor\\Iron.dds", bytes(payload), true)
    });
    const auto output = root / "Iron.dds";

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("extractFile", {
        {"archivePath", path.string()},
        {"innerPath", "textures/armor/IRON.dds"},
        {"outputPath", output.string()}
    });
    REQUIRE(result.has_value());
    const auto extracted = readBytes(output);
    REQUIRE(extracted.size() == 128 + payload.size());
    CHECK(extracted[0] == std::byte{'D'});
    CHECK(extracted[1] == std::byte{'D'});
    CHECK(extracted[2] == std::byte{'S'});
    CHECK(extracted[3] == std::byte{' '});
    CHECK(std::vector<std::byte>(extracted.begin() + 128, extracted.end()) == bytes(payload));
}

TEST_CASE("Radicle archive backend previews a DDS entry as a PNG data URL") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeTextureArchive(root, "preview.ba2", {
        textureEntry("Textures\\Preview.dds", rgba8Dds())
    });

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("previewTexture", {
        {"archivePath", path.string()},
        {"innerPath", "Textures\\Preview.dds"}
    });
    REQUIRE(result.has_value());
    const auto url = result->at("dataUrl").get<std::string>();
    CHECK(url.starts_with("data:image/png;base64,"));
    CHECK(result->at("bytes").get<std::size_t>() > 0);
}

TEST_CASE("Radicle archive backend rejects previewing a non-DDS entry") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "nope.ba2", {entry("A.txt", "not a texture")});

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("previewTexture", {
        {"archivePath", path.string()},
        {"innerPath", "A.txt"}
    });
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveRequestInvalid");
}

TEST_CASE("Radicle archive backend compares GNRL and DX10 archives by content") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto general = writeArchive(root, "general.ba2", {
        entry("Shared.txt", "same payload")
    });
    const auto texture = writeTextureArchive(root, "texture.ba2", {
        textureEntry("Shared.dds", bytes("same payload"))
    });

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("compare", {
        {"archiveA", general.string()},
        {"archiveB", texture.string()}
    });
    REQUIRE(result.has_value());
    CHECK(result->at("identicalCount") == 0);
    CHECK(result->at("removed") == nlohmann::json::array({"Shared.txt"}));
    CHECK(result->at("added") == nlohmann::json::array({"Shared.dds"}));
}

TEST_CASE("Radicle archive backend lists and extracts Windows-1252 entry names as UTF-8") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "voices.ba2", {entry("Sound\\Voice\\MarXa_F.fuz", "voice")});
    auto data = readBytes(path);
    const std::string_view placeholder = "MarXa_F";
    const auto at = std::search(data.begin(), data.end(), placeholder.begin(), placeholder.end(),
                                [](std::byte b, char c) { return b == static_cast<std::byte>(c); });
    REQUIRE(at != data.end());
    *(at + 3) = std::byte{0xED};
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    const std::string name = "Sound\\Voice\\Mar\xC3\xAD" "a_F.fuz";

    fo4ide::archive::RadicleArchiveBackend backend;
    const auto listed = backend.invoke("list", listArguments(path));
    REQUIRE(listed.has_value());
    CHECK(listed->at("entries")[0].at("path") == name);
    CHECK_NOTHROW(listed->dump());

    const auto output = root / "out";
    const nlohmann::json args{
        {"archivePath", path.string()},
        {"innerPaths", nlohmann::json::array({name})},
        {"outputDirectory", output.string()}
    };
    const auto extracted = backend.invoke("extractSelected", args);
    REQUIRE(extracted.has_value());
    CHECK(readBytes(output / "Sound" / "Voice" / std::filesystem::path(std::u8string(u8"Mar\u00EDa_F.fuz"))) == bytes("voice"));
}

TEST_CASE("Radicle archive backend refuses to extract over its own archive") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "self.ba2", {entry("A.txt", "payload")});
    const auto before = readBytes(path);
    fo4ide::archive::RadicleArchiveBackend backend;

    const auto direct = backend.invoke("extractFile", {
        {"archivePath", path.string()},
        {"innerPath", "A.txt"},
        {"outputPath", path.string()}
    });
    REQUIRE_FALSE(direct.has_value());
    CHECK(direct.error().type == "ArchiveRequestInvalid");
    CHECK(readBytes(path) == before);
}

TEST_CASE("Radicle archive backend refuses a selected or all extraction onto the source archive") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "self.ba2", {
        entry("A.txt", "payload"),
        entry("self.ba2", "replacement")
    });
    const auto before = readBytes(path);
    fo4ide::archive::RadicleArchiveBackend backend;

    const auto selected = backend.invoke("extractSelected", {
        {"archivePath", path.string()},
        {"innerPaths", nlohmann::json::array({"self.ba2"})},
        {"outputDirectory", root.string()}
    });
    REQUIRE_FALSE(selected.has_value());
    CHECK(selected.error().type == "ArchiveRequestInvalid");

    const auto all = backend.invoke("extractAll", {
        {"archivePath", path.string()},
        {"outputDirectory", root.string()},
        {"filter", ""},
        {"limit", 0},
        {"filterMode", "simple"}
    });
    REQUIRE_FALSE(all.has_value());
    CHECK(all.error().type == "ArchiveRequestInvalid");
    CHECK(readBytes(path) == before);
    CHECK_FALSE(std::filesystem::exists(root / "A.txt"));
}

TEST_CASE("Radicle archive backend refuses to replace an existing output without overwrite") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "extract.ba2", {entry("A.txt", "from archive")});
    const auto output = root / "out";
    std::filesystem::create_directories(output);
    std::ofstream(output / "A.txt", std::ios::binary | std::ios::trunc) << "edited";
    fo4ide::archive::RadicleArchiveBackend backend;

    const nlohmann::json selected{
        {"archivePath", path.string()},
        {"innerPaths", nlohmann::json::array({"A.txt"})},
        {"outputDirectory", output.string()}
    };
    const auto refused = backend.invoke("extractSelected", selected);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "ArchiveRequestInvalid");
    CHECK(readBytes(output / "A.txt") == bytes("edited"));

    const nlohmann::json all{
        {"archivePath", path.string()},
        {"outputDirectory", output.string()},
        {"filter", ""},
        {"limit", 0},
        {"filterMode", "simple"}
    };
    const auto refusedAll = backend.invoke("extractAll", all);
    REQUIRE_FALSE(refusedAll.has_value());
    CHECK(refusedAll.error().type == "ArchiveRequestInvalid");
    CHECK(readBytes(output / "A.txt") == bytes("edited"));

    auto overwriteSelected = selected;
    overwriteSelected["overwrite"] = true;
    const auto replaced = backend.invoke("extractSelected", overwriteSelected);
    REQUIRE(replaced.has_value());
    CHECK(readBytes(output / "A.txt") == bytes("from archive"));

    auto overwriteAll = all;
    overwriteAll["overwrite"] = true;
    const auto replacedAll = backend.invoke("extractAll", overwriteAll);
    REQUIRE(replacedAll.has_value());
}

TEST_CASE("ArchiveService stages the packed archive and keeps the previous one on failure") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto source = root / "src";
    std::filesystem::create_directories(source);
    const auto output = root / "packed.ba2";
    std::ofstream(output, std::ios::binary) << "old";
    std::ofstream(output.string() + ".previous", std::ios::binary) << "unrelated backup";
    std::ofstream(root / "Archive2.exe", std::ios::binary) << "stub";

    fo4ide::settings::Settings settings;
    settings.archive2Path = root / "Archive2.exe";
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "fo4ide.exe");
    fo4ide::archive::RadicleArchiveBackend backend;
    PackRunner runner;
    fo4ide::archive::ArchiveService service(runner, locator, backend);

    runner.payload = "partial";
    runner.exitCode = 1;
    const auto failed = service.pack({source}, output, "General", root, true, false, true);
    REQUIRE_FALSE(failed.has_value());
    CHECK(readBytes(output) == bytes("old"));

    runner.payload = "new-archive";
    runner.exitCode = 0;
    const auto packed = service.pack({source}, output, "General", root, true, false, true);
    REQUIRE(packed.has_value());
    CHECK(readBytes(output) == bytes("new-archive"));
    CHECK(readBytes(output.string() + ".previous") == bytes("unrelated backup"));
    for (const auto& item : std::filesystem::directory_iterator(root)) {
        CHECK_FALSE(item.path().filename().string().starts_with("packed.packing-"));
    }
}

// Detects: Pack must refuse an existing output without overwrite and must refuse official archive names even with it.
TEST_CASE("ArchiveService pack refuses an existing output without overwrite and always refuses official archive names") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto source = root / "src";
    std::filesystem::create_directories(source);
    std::ofstream(root / "Archive2.exe", std::ios::binary) << "stub";

    fo4ide::settings::Settings settings;
    settings.archive2Path = root / "Archive2.exe";
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "fo4ide.exe");
    fo4ide::archive::RadicleArchiveBackend backend;
    PackRunner runner;
    fo4ide::archive::ArchiveService service(runner, locator, backend);
    runner.payload = "new-archive";
    runner.exitCode = 0;

    const auto output = root / "packed.ba2";
    std::ofstream(output, std::ios::binary) << "old";
    const auto refused = service.pack({source}, output, "General", root, true);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "ArchiveOutputExists");
    CHECK(readBytes(output) == bytes("old"));
    CHECK(runner.calls == 0);

    const auto missingExtension = service.pack({source}, root / "packed", "General", root, true);
    REQUIRE_FALSE(missingExtension.has_value());
    CHECK(missingExtension.error().type == "ArchiveOutputExists");

    const auto replaced = service.pack({source}, output, "General", root, true, false, true);
    REQUIRE(replaced.has_value());
    CHECK(readBytes(output) == bytes("new-archive"));

    const auto fresh = service.pack({source}, root / "fresh.ba2", "General", root, true);
    REQUIRE(fresh.has_value());
    CHECK(readBytes(root / "fresh.ba2") == bytes("new-archive"));

    const int callsBefore = runner.calls;
    for (const char* name : {"Fallout4 - Main.ba2", "FALLOUT4 - TEXTURES1.BA2", "DLCRobot - Main.ba2",
                             "DLCUltraHighResolution - Textures01.ba2", "ccBGSFO4001-PipBoy(Black) - Main.ba2"}) {
        std::ofstream(root / name, std::ios::binary) << "vanilla";
        for (const bool overwrite : {false, true}) {
            const auto official = service.pack({source}, root / name, "General", root, true, false, overwrite);
            REQUIRE_FALSE(official.has_value());
            CHECK(official.error().type == "ArchiveOutputOfficial");
            CHECK(readBytes(root / name) == bytes("vanilla"));
        }
    }
    const auto noExtension = service.pack({source}, root / "Fallout4 - Main", "General", root, true, false, true);
    REQUIRE_FALSE(noExtension.has_value());
    CHECK(noExtension.error().type == "ArchiveOutputOfficial");
    CHECK(runner.calls == callsBefore);

    CHECK(service.pack({source}, root / "ccFoo - Main.ba2", "General", root, true).has_value());
}

TEST_CASE("ArchiveService blocks Data/ writes while Fallout4 or CreationKit runs") {
    for (const char* processName : {"Fallout4.exe", "CreationKit.exe"}) {
        GuardedArchiveFixture fx({"notepad.exe", processName});
        const auto packOutput = fx.gameData / "Packed - Main.ba2";
        const auto packed = fx.service.pack({fx.source}, packOutput, "General", fx.root, true);
        REQUIRE_FALSE(packed.has_value());
        CHECK(packed.error().type == "GameOrCkRunning");
        CHECK(fx.runner.calls == 0);
        CHECK_FALSE(std::filesystem::exists(packOutput));

        const auto extractFile = fx.service.extractFile(fx.archive, "A.txt", fx.gameData / "A.txt");
        REQUIRE_FALSE(extractFile.has_value());
        CHECK(extractFile.error().type == "GameOrCkRunning");
        CHECK_FALSE(std::filesystem::exists(fx.gameData / "A.txt"));

        const auto selected = fx.service.extractSelected(fx.archive, {"A.txt"}, fx.gameData / "sel");
        REQUIRE_FALSE(selected.has_value());
        CHECK(selected.error().type == "GameOrCkRunning");

        const auto all = fx.service.extractAll(fx.archive, fx.gameData / "all", "", 0, "simple");
        REQUIRE_FALSE(all.has_value());
        CHECK(all.error().type == "GameOrCkRunning");
        CHECK_FALSE(std::filesystem::exists(fx.gameData / "all"));
    }
}

TEST_CASE("ArchiveService allows writes outside Data/ and Data/ writes when the game is closed") {
    GuardedArchiveFixture running({"Fallout4.exe"});
    const auto outside = running.root / "staging" / "packed.ba2";
    std::filesystem::create_directories(outside.parent_path());
    CHECK(running.service.pack({running.source}, outside, "General", running.root, true).has_value());
    CHECK(running.service.extractFile(running.archive, "A.txt", running.root / "out" / "A.txt").has_value());

    GuardedArchiveFixture closed({"notepad.exe"});
    const auto inside = closed.gameData / "packed.ba2";
    CHECK(closed.service.pack({closed.source}, inside, "General", closed.root, true).has_value());
    CHECK(std::filesystem::exists(inside));
}

// Detects: the Pack RPC must forward overwrite (arg 6) and must answer an existing output with EXISTS so the panel can offer a replace.
TEST_CASE("Archive RPC Pack answers EXISTS for an existing output and replaces it only with overwrite") {
    GuardedArchiveFixture fx({"notepad.exe"});
    const auto output = fx.root / "staging" / "rpc.ba2";
    std::filesystem::create_directories(output.parent_path());
    std::ofstream(output, std::ios::binary) << "old";

    auto args = fx.packArgs(output, true, false);
    const auto asked = fx.target.invoke("Pack", args);
    REQUIRE(asked.has_value());
    CHECK(asked->get<std::string>().starts_with("EXISTS:"));
    CHECK(readBytes(output) == bytes("old"));
    CHECK(fx.runner.calls == 0);

    args.push_back(true);
    const auto replaced = fx.target.invoke("Pack", args);
    REQUIRE(replaced.has_value());
    CHECK(replaced->get<std::string>().starts_with("RESULT: success"));
    CHECK(readBytes(output) == bytes("new-archive"));

    auto official = fx.packArgs(fx.root / "staging" / "Fallout4 - Main.ba2", true, false);
    official.push_back(true);
    const auto vanilla = fx.target.invoke("Pack", official);
    REQUIRE(vanilla.has_value());
    CHECK(vanilla->get<std::string>().starts_with("Error:"));
}

TEST_CASE("Archive RPC forwards forceGameDataOverride and keeps MCP extraction guarded") {
    GuardedArchiveFixture fx({"Fallout4.exe"});
    const auto output = fx.gameData / "Packed - Main.ba2";

    const auto defaultPack = fx.target.invoke("Pack", fx.packArgs(output, false, false));
    REQUIRE(defaultPack.has_value());
    CHECK(defaultPack->get<std::string>().starts_with("Error:"));
    CHECK(defaultPack->get<std::string>().find("Refusing to write into Fallout 4 Data/") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(output));

    const auto falsePack = fx.target.invoke("Pack", fx.packArgs(output, true, false));
    REQUIRE(falsePack.has_value());
    CHECK(falsePack->get<std::string>().starts_with("Error:"));
    CHECK_FALSE(std::filesystem::exists(output));

    const auto forcedPack = fx.target.invoke("Pack", fx.packArgs(output, true, true));
    REQUIRE(forcedPack.has_value());
    CHECK_FALSE(forcedPack->get<std::string>().starts_with("Error:"));
    CHECK(readBytes(output) == bytes("new-archive"));

    const auto blockedFile = fx.target.invoke(
        "ExtractFile", nlohmann::json::array({fx.archive.string(), "A.txt", (fx.gameData / "A.txt").string(), false}));
    REQUIRE(blockedFile.has_value());
    CHECK(blockedFile->get<std::string>().starts_with("Error:"));
    CHECK_FALSE(std::filesystem::exists(fx.gameData / "A.txt"));
    const auto forcedFile = fx.target.invoke(
        "ExtractFile", nlohmann::json::array({fx.archive.string(), "A.txt", (fx.gameData / "A.txt").string(), false, true}));
    REQUIRE(forcedFile.has_value());
    CHECK_FALSE(forcedFile->get<std::string>().starts_with("Error:"));
    CHECK(readBytes(fx.gameData / "A.txt") == bytes("from archive"));

    const auto selectedArgs = [&](bool force) {
        auto args = nlohmann::json::array({fx.archive.string(), nlohmann::json::array({"A.txt"}).dump(),
                                           (fx.gameData / "sel").string(), false});
        if (force) args.push_back(true);
        return args;
    };
    CHECK(fx.target.invoke("ExtractSelected", selectedArgs(false))->get<std::string>().starts_with("Error:"));
    CHECK_FALSE(fx.target.invoke("ExtractSelected", selectedArgs(true))->get<std::string>().starts_with("Error:"));
    CHECK(readBytes(fx.gameData / "sel" / "A.txt") == bytes("from archive"));
    CHECK(fx.target.invoke("ExtractSelectedForMcp", selectedArgs(true))->get<std::string>().starts_with("Error:"));

    const auto allArgs = [&](bool force) {
        auto args = nlohmann::json::array({fx.archive.string(), (fx.gameData / "all").string(), "", 0, "simple", false});
        if (force) args.push_back(true);
        return args;
    };
    CHECK(fx.target.invoke("ExtractAll", allArgs(false))->get<std::string>().starts_with("Error:"));
    CHECK_FALSE(fx.target.invoke("ExtractAll", allArgs(true))->get<std::string>().starts_with("Error:"));
    CHECK(readBytes(fx.gameData / "all" / "A.txt") == bytes("from archive"));
    CHECK(fx.target.invoke("ExtractAllForMcp", allArgs(true))->get<std::string>().starts_with("Error:"));
}

TEST_CASE("Bulk extraction preserves each indexed entry after filtering") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    std::filesystem::create_directories(root);
    std::vector<fo4::archive::Ba2GeneralEntry> entries;
    for (int index = 0; index < 128; ++index) {
        const auto name = "file" + std::to_string(index) + ".txt";
        entries.push_back(entry(name, "payload" + std::to_string(index)));
    }
    const auto archive = writeArchive(root, "many.ba2", std::move(entries));
    const auto output = root / "output";
    fo4ide::archive::RadicleArchiveBackend backend;
    const auto result = backend.invoke("extractAll", {
        {"archivePath", archive.string()}, {"outputDirectory", output.string()},
        {"filter", "file1"}, {"filterMode", "simple"}, {"overwrite", false}
    });
    REQUIRE(result.has_value());
    CHECK(readBytes(output / "file1.txt") == bytes("payload1"));
    CHECK(readBytes(output / "file127.txt") == bytes("payload127"));
    CHECK_FALSE(std::filesystem::exists(output / "file2.txt"));
}

TEST_CASE("ArchiveService refuses a pack source whose path contains a comma") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto source = root / "A,B";
    std::filesystem::create_directories(source);
    std::ofstream(root / "Archive2.exe", std::ios::binary) << "stub";

    fo4ide::settings::Settings settings;
    settings.archive2Path = root / "Archive2.exe";
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "fo4ide.exe");
    fo4ide::archive::RadicleArchiveBackend backend;
    PackRunner runner;
    fo4ide::archive::ArchiveService service(runner, locator, backend);

    const auto result = service.pack({source}, root / "out.ba2", "General", root, true);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ArchiveSourceAmbiguous");
    CHECK(runner.calls == 0);
}

// Detects: the catalog must expose archive_list so the MCP surface can read a BA2 index with filter and limit through the real archive target.
TEST_CASE("MCP archive_list lists, filters and caps BA2 entries through the real catalog") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = writeArchive(root, "list.ba2", {
        entry("Meshes\\One.nif", "mesh"), entry("Scripts\\Quest.pex", "script"), entry("Scripts\\Other.pex", "other")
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

    const auto all = registry.call("archive_list", {{"archive_path", path.string()}});
    REQUIRE_FALSE(all.isError);
    const auto listed = nlohmann::json::parse(all.text);
    CHECK(listed.at("totalCount") == 3);
    CHECK(listed.at("entries").size() == 3);

    const auto filtered = registry.call("archive_list", {{"archive_path", path.string()}, {"filter", "scripts"}});
    REQUIRE_FALSE(filtered.isError);
    CHECK(nlohmann::json::parse(filtered.text).at("entries").size() == 2);

    const auto capped = registry.call("archive_list", {{"archive_path", path.string()}, {"limit", 1}});
    REQUIRE_FALSE(capped.isError);
    const auto cappedBody = nlohmann::json::parse(capped.text);
    CHECK(cappedBody.at("entries").size() == 1);
    CHECK(cappedBody.at("truncated").get<bool>());
}

// Must catch: scan_textures must reach the real archive target from the catalog, report BA2 and loose findings with their archive, scope a plugin to its own archives in a game Data folder, and refuse a call with no scope.
TEST_CASE("MCP scan_textures reports BA2 and loose findings and scopes a plugin through the real catalog") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "data";
    std::filesystem::create_directories(data);
    std::ofstream(data / "Fallout4.esm", std::ios::binary) << "stub";
    std::ofstream(data / "Mod.esp", std::ios::binary) << "stub";
    std::ofstream(data / "Loose.dds", std::ios::binary) << "not a dds";
    writeTextureArchive(data, "Mod - Textures.ba2", {
        textureEntry("Textures\\Bad.dds", bytes("dds-payload")),
        textureEntry("Textures\\Good.dds", bytes(std::string(64, 'x')))
    });
    writeTextureArchive(data, "Other - Textures.ba2", {textureEntry("Textures\\Other.dds", bytes("dds-payload"))});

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

    const auto whole = registry.call("scan_textures", {{"roots", data.string()}});
    REQUIRE_FALSE(whole.isError);
    const auto all = nlohmann::json::parse(whole.text);
    CHECK(all.at("archivesScanned") == 2);
    CHECK(all.at("texturesScanned") == 4);
    CHECK(all.at("errors") == 3);
    CHECK_FALSE(all.at("truncated").get<bool>());

    const auto scoped = registry.call("scan_textures", {{"plugin_path", (data / "Mod.esp").string()}});
    REQUIRE_FALSE(scoped.isError);
    const auto own = nlohmann::json::parse(scoped.text);
    CHECK(own.at("archivesScanned") == 1);
    CHECK(own.at("texturesScanned") == 2);
    REQUIRE(own.at("findings").size() == 1);
    CHECK(own.at("findings")[0].at("code") == "BA2_CHUNK_SIZE_MISMATCH");
    CHECK(own.at("findings")[0].at("severity") == "error");
    CHECK(own.at("findings")[0].at("path") == "Textures\\Bad.dds");
    CHECK(own.at("findings")[0].at("archive").get<std::string>().ends_with("Mod - Textures.ba2"));

    const auto capped = registry.call("scan_textures", {{"roots", data.string()}, {"limit", 1}});
    REQUIRE_FALSE(capped.isError);
    const auto cappedBody = nlohmann::json::parse(capped.text);
    CHECK(cappedBody.at("findings").size() == 1);
    CHECK(cappedBody.at("truncated").get<bool>());
    CHECK(cappedBody.at("errors") == 3);

    const auto none = registry.call("scan_textures", nlohmann::json::object());
    CHECK(none.text.find("provide roots") != std::string::npos);
}

TEST_CASE("ArchiveService::exportMod writes loose Data layout and native Radicle BA2 archives") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto srcDir = root / "src";
    std::filesystem::create_directories(srcDir / "Meshes" / "MyMod");
    std::filesystem::create_directories(srcDir / "Scripts");
    std::filesystem::create_directories(srcDir / "Meshes" / "Actors" / "Character" / "Behaviors");

    const auto writeText = [](const std::filesystem::path& p, std::string_view text) {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    };
    const auto espPath = srcDir / "MyMod.esp";
    const auto nifPath = srcDir / "Meshes" / "MyMod" / "Crate.nif";
    const auto pexPath = srcDir / "Scripts" / "MyQuest.pex";
    const auto hkxPath = srcDir / "Meshes" / "Actors" / "Character" / "Behaviors" / "MyBehavior.hkx";
    writeText(espPath, "TES4_FAKE_PLUGIN");
    writeText(nifPath, "NIF_BYTES");
    writeText(pexPath, "PEX_BYTES");
    writeText(hkxPath, "HKX_BYTES");

    fo4ide::settings::Settings settings;
    settings.mo2InstancePath = root;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::app::test::FakeRunner runner;
    fo4ide::tools::Locator locator(shared, root / "fo4ide");
    fo4ide::archive::RadicleArchiveBackend backend;
    fo4ide::archive::ArchiveService service(runner, locator, backend);

    fo4ide::archive::ModExportRequest looseReq;
    looseReq.modName = "MyMod";
    looseReq.outputDir = root / "out_loose";
    looseReq.format = "loose";
    looseReq.overwrite = true;
    looseReq.plugins = {{"MyMod.esp", espPath}};
    looseReq.assets = {
        {nifPath, "Meshes\\MyMod\\Crate.nif"},
        {pexPath, "Scripts\\MyQuest.pex"},
        {hkxPath, "Meshes\\Actors\\Character\\Behaviors\\MyBehavior.hkx"},
    };
    const auto looseRes = service.exportMod(looseReq);
    REQUIRE(looseRes.has_value());
    CHECK(looseRes->at("ok") == true);
    CHECK(looseRes->at("looseFileCount") == 3);
    CHECK(std::filesystem::is_regular_file(root / "out_loose" / "MyMod.esp"));
    CHECK(std::filesystem::is_regular_file(root / "out_loose" / "Meshes" / "MyMod" / "Crate.nif"));
    CHECK(std::filesystem::is_regular_file(root / "out_loose" / "Scripts" / "MyQuest.pex"));

    fo4ide::archive::ModExportRequest ba2Req = looseReq;
    ba2Req.outputDir = root / "out_ba2";
    ba2Req.format = "ba2";
    ba2Req.compress = true;
    const auto ba2Res = service.exportMod(ba2Req);
    REQUIRE(ba2Res.has_value());
    CHECK(ba2Res->at("ok") == true);
    CHECK(ba2Res->at("mainArchiveCount") == 3);
    CHECK(ba2Res->at("textureArchiveCount") == 0);
    const auto mainBa2 = root / "out_ba2" / "MyMod - Main.ba2";
    REQUIRE(std::filesystem::is_regular_file(mainBa2));
    const auto listed = service.list(mainBa2, "", 100, "simple");
    REQUIRE(listed.has_value());
    CHECK(listed->at("totalCount") == 3);
}

TEST_CASE("ArchiveService::exportMod refuses existing output before writing any file") {
    ModExportFixture fx;
    const auto esp = fx.write("MyMod.esp", "TES4_FAKE_PLUGIN");
    const auto pex = fx.write("Scripts/MyQuest.pex", "PEX_BYTES");
    const auto out = fx.root / "out";
    std::filesystem::create_directories(out / "Scripts");
    std::ofstream(out / "Scripts" / "MyQuest.pex", std::ios::binary) << "old";

    fo4ide::archive::ModExportRequest loose;
    loose.modName = "MyMod";
    loose.outputDir = out;
    loose.format = "loose";
    loose.plugins = {{"MyMod.esp", esp}};
    loose.assets = {{pex, "Scripts\\MyQuest.pex"}};
    const auto refusedLoose = fx.service.exportMod(loose);
    REQUIRE_FALSE(refusedLoose.has_value());
    CHECK(refusedLoose.error().type == "ModOutputExists");
    CHECK_FALSE(std::filesystem::exists(out / "MyMod.esp"));
    CHECK(readBytes(out / "Scripts" / "MyQuest.pex") == bytes("old"));

    auto ba2 = loose;
    ba2.format = "ba2";
    std::ofstream(out / "MyMod - Main.ba2", std::ios::binary) << "old";
    const auto refusedBa2 = fx.service.exportMod(ba2);
    REQUIRE_FALSE(refusedBa2.has_value());
    CHECK(refusedBa2.error().type == "ModOutputExists");
    CHECK_FALSE(std::filesystem::exists(out / "MyMod.esp"));
    CHECK(readBytes(out / "MyMod - Main.ba2") == bytes("old"));

    ba2.overwrite = true;
    const auto replaced = fx.service.exportMod(ba2);
    REQUIRE(replaced.has_value());
    CHECK(std::filesystem::is_regular_file(out / "MyMod.esp"));
}

TEST_CASE("ArchiveService::exportMod rejects names and asset paths that escape the output folder") {
    ModExportFixture fx;
    const auto esp = fx.write("MyMod.esp", "TES4_FAKE_PLUGIN");
    const auto nif = fx.write("Meshes/foo..bar.nif", "NIF_BYTES");
    const auto out = fx.root / "out";

    fo4ide::archive::ModExportRequest request;
    request.modName = "MyMod";
    request.outputDir = out;
    request.format = "loose";
    request.plugins = {{"MyMod.esp", esp}};

    for (const char* badName : {"..\\evil.esp", "../evil.esp", "..", "sub\\evil.esp", "C:evil.esp", "NUL.esp", "con", "Com1.esp", "evil.esp.", "evil.esp "}) {
        auto bad = request;
        bad.plugins = {{badName, esp}};
        const auto result = fx.service.exportMod(bad);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().type == "ModNameInvalid");
    }
    for (const char* badMod : {"..\\evil", "a/b", "..", "D:evil", "AUX", "lpt9"}) {
        auto bad = request;
        bad.modName = badMod;
        bad.format = "ba2";
        bad.assets = {{nif, "Meshes\\foo..bar.nif"}};
        const auto result = fx.service.exportMod(bad);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().type == "ModNameInvalid");
    }
    for (const char* badRel : {"..\\evil.nif", "Meshes\\..\\..\\evil.nif", "../evil.nif", "C:\\evil.nif"}) {
        auto bad = request;
        bad.assets = {{nif, badRel}};
        REQUIRE_FALSE(fx.service.exportMod(bad).has_value());
    }
    CHECK_FALSE(std::filesystem::exists(out));
    CHECK_FALSE(std::filesystem::exists(fx.root / "evil.esp"));
    CHECK_FALSE(std::filesystem::exists(fx.root / "evil.nif"));

    auto good = request;
    good.assets = {{nif, "Meshes\\foo..bar.nif"}};
    const auto ok = fx.service.exportMod(good);
    REQUIRE(ok.has_value());
    CHECK(std::filesystem::is_regular_file(out / "Meshes" / "foo..bar.nif"));
}

TEST_CASE("ArchiveService::exportMod removes what it wrote when a later step fails") {
    ModExportFixture fx;
    const auto esp = fx.write("MyMod.esp", "TES4_FAKE_PLUGIN");
    const auto badDds = fx.write("Textures/Broken_d.dds", "NOT_A_DDS");
    const auto out = fx.root / "out";

    fo4ide::archive::ModExportRequest request;
    request.modName = "MyMod";
    request.outputDir = out;
    request.format = "ba2";
    request.plugins = {{"MyMod.esp", esp}};
    request.assets = {{badDds, "Textures\\Broken_d.dds"}};
    const auto failed = fx.service.exportMod(request);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().type == "ModExportFailed");
    CHECK_FALSE(std::filesystem::exists(out));

    std::filesystem::create_directories(out);
    const auto failedExisting = fx.service.exportMod(request);
    REQUIRE_FALSE(failedExisting.has_value());
    CHECK(std::filesystem::is_directory(out));
    CHECK_FALSE(std::filesystem::exists(out / "MyMod.esp"));
}

TEST_CASE("ArchiveService::exportMod packs textures into a separate Textures.ba2") {
    ModExportFixture fx;
    const auto nif = fx.write("Meshes/Crate.nif", "NIF_BYTES");
    const auto dds = fx.write("Textures/MyMod/Crate_d.dds", rgba8Dds());
    const auto out = fx.root / "out";

    fo4ide::archive::ModExportRequest request;
    request.modName = "MyMod";
    request.outputDir = out;
    request.format = "ba2";
    request.assets = {{nif, "Meshes\\Crate.nif"}, {dds, "Textures\\MyMod\\Crate_d.dds"}};
    const auto result = fx.service.exportMod(request);
    REQUIRE(result.has_value());
    CHECK(result->at("mainArchiveCount") == 1);
    CHECK(result->at("textureArchiveCount") == 1);
    const auto texBa2 = out / "MyMod - Textures.ba2";
    REQUIRE(std::filesystem::is_regular_file(texBa2));
    REQUIRE(std::filesystem::is_regular_file(out / "MyMod - Main.ba2"));
    const auto listed = fx.service.list(texBa2, "", 100, "simple");
    REQUIRE(listed.has_value());
    CHECK(listed->at("totalCount") == 1);
}

TEST_CASE("ArchiveService::pack falls back to native Radicle BA2 when Archive2 is missing") {
    ModExportFixture fx;
    if (!fx.locator.resolve(fo4ide::tools::Tool::Archive2).empty()) return;
    fx.write("Meshes/foo..bar.nif", "NIF_BYTES");
    fx.write("Meshes/Crate.nif", "NIF_BYTES_2");
    const auto output = fx.root / "native.ba2";
    const auto packed = fx.service.pack({fx.root / "src" / "Meshes"}, output, "General", fx.root / "src", true);
    REQUIRE(packed.has_value());
    CHECK(fx.runner.calls == 0);
    const auto listed = fx.service.list(output, "", 100, "simple");
    REQUIRE(listed.has_value());
    CHECK(listed->at("totalCount") == 2);
}

// Detects: previews must not run on binary entries, must not split a UTF-8 character at the cap and must label an image as an image.
TEST_CASE("Radicle archive backend previews text, DDS and unsupported entries") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    std::string wide = "a";
    for (int i = 0; i < 40000; ++i) wide += "\xC3\xA9";
    const auto general = writeArchive(root, "mixed.ba2", {
        entry("Interface\\notes.txt", "Hello"),
        entry("Interface\\legacy.ini", "caf\xE9"),
        entry("Interface\\long.json", wide, true),
        entry("Meshes\\Thing.nif", "mesh")
    });
    const auto textures = writeTextureArchive(root, "tex.ba2", {textureEntry("Textures\\Preview.dds", rgba8Dds())});
    fo4ide::archive::RadicleArchiveBackend backend;
    const auto preview = [&](const std::filesystem::path& archive, std::string inner) {
        return backend.invoke("previewEntry", {{"archivePath", archive.string()}, {"innerPath", std::move(inner)}});
    };

    const auto text = preview(general, "Interface\\notes.txt");
    REQUIRE(text.has_value());
    CHECK(text->at("kind") == "text");
    CHECK(text->at("text") == "Hello");
    CHECK(text->at("truncated") == false);

    const auto legacy = preview(general, "Interface\\legacy.ini");
    REQUIRE(legacy.has_value());
    CHECK(legacy->at("text") == "caf\xC3\xA9");

    const auto longText = preview(general, "Interface\\long.json");
    REQUIRE(longText.has_value());
    CHECK(longText->at("truncated") == true);
    CHECK(longText->at("bytes").get<std::size_t>() == wide.size());
    const auto shown = longText->at("text").get<std::string>();
    CHECK(shown.size() == 65535);
    CHECK(fo4::text::is_valid_utf8(shown));

    const auto none = preview(general, "Meshes\\Thing.nif");
    REQUIRE(none.has_value());
    CHECK(none->at("kind") == "none");
    CHECK(none->at("reason").get<std::string>().find(".nif") != std::string::npos);

    const auto image = preview(textures, "Textures\\Preview.dds");
    REQUIRE(image.has_value());
    CHECK(image->at("kind") == "image");
    CHECK(image->at("dataUrl").get<std::string>().starts_with("data:image/png;base64,"));

    const auto missing = preview(general, "Interface\\gone.txt");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "ArchiveRequestInvalid");
}

// Detects: a version rewrite must set the new version, must keep every entry and must not touch the source archive.
TEST_CASE("ArchiveService::rewriteVersion writes v8 and v1 copies of a GNRL archive and leaves the source alone") {
    ModExportFixture fx;
    std::filesystem::create_directories(fx.root);
    const auto source = writeArchive(fx.root, "mod.ba2", {
        entry("Scripts\\A.pex", "alpha"),
        entry("Scripts\\B.pex", std::string(2048, 'B'), true)
    });
    const auto before = readBytes(source);

    const auto ng = fx.service.rewriteVersion(source, fx.root / "mod_ng.ba2", 8);
    REQUIRE(ng.has_value());
    CHECK(ng->at("type") == "General");
    CHECK(ng->at("fromVersion") == 1);
    CHECK(ng->at("version") == 8);
    CHECK(ng->at("entries") == 2);
    REQUIRE(ng->at("diagnostics").size() == 1);
    CHECK(ng->at("diagnostics").at(0).at("code") == "BA2_NON_V1_VERSION");
    const auto v8 = fo4::archive::read_ba2_general_file(fx.root / "mod_ng.ba2");
    CHECK(v8.version == 8);
    REQUIRE(v8.entries.size() == 2);
    CHECK(fo4::archive::extract_ba2_general_entry(v8.entries[1]) == bytes(std::string(2048, 'B')));

    const auto og = fx.service.rewriteVersion(fx.root / "mod_ng.ba2", fx.root / "mod_og.ba2", 1);
    REQUIRE(og.has_value());
    CHECK(og->at("fromVersion") == 8);
    CHECK(og->at("diagnostics").empty());
    CHECK(fo4::archive::read_ba2_general_file(fx.root / "mod_og.ba2").version == 1);
    CHECK(readBytes(source) == before);
}

TEST_CASE("ArchiveService::rewriteVersion rewrites DX10 archives and reports console tile modes") {
    ModExportFixture fx;
    std::filesystem::create_directories(fx.root);
    auto tiled = textureEntry("Textures\\Tiled_d.dds", rgba8Dds());
    tiled.texture.tile_mode = 0;
    const auto source = writeTextureArchive(fx.root, "tex.ba2", {textureEntry("Textures\\Linear_d.dds", rgba8Dds()), tiled});

    const auto og = fx.service.rewriteVersion(source, fx.root / "tex_og.ba2", 1);
    REQUIRE(og.has_value());
    CHECK(og->at("type") == "DX10");
    CHECK(og->at("fromVersion") == 8);
    REQUIRE(og->at("diagnostics").size() == 1);
    CHECK(og->at("diagnostics").at(0).at("code") == "BA2_DX10_NON_PC_TILE_MODE");
    CHECK(og->at("diagnostics").at(0).at("entryPath") == "Textures\\Tiled_d.dds");
    const auto written = fo4::archive::read_ba2_texture_file(fx.root / "tex_og.ba2");
    CHECK(written.version == 1);
    CHECK(written.entries.size() == 2);
}

TEST_CASE("ArchiveService::rewriteVersion refuses in-place, official, existing and invalid requests") {
    ModExportFixture fx;
    std::filesystem::create_directories(fx.root);
    const auto source = writeArchive(fx.root, "mod.ba2", {entry("Scripts\\A.pex", "alpha")});
    const auto before = readBytes(source);

    const auto inPlace = fx.service.rewriteVersion(source, source, 8, true);
    REQUIRE_FALSE(inPlace.has_value());
    CHECK(inPlace.error().type == "ArchiveOutputIsSource");
    const auto official = fx.service.rewriteVersion(source, fx.root / "Fallout4 - Meshes.ba2", 8);
    REQUIRE_FALSE(official.has_value());
    CHECK(official.error().type == "ArchiveOutputOfficial");
    const auto badVersion = fx.service.rewriteVersion(source, fx.root / "x.ba2", 7);
    REQUIRE_FALSE(badVersion.has_value());
    CHECK(badVersion.error().type == "ArchiveVersionInvalid");
    const auto gone = fx.service.rewriteVersion(fx.root / "none.ba2", fx.root / "x.ba2", 8);
    REQUIRE_FALSE(gone.has_value());
    CHECK(gone.error().type == "ArchiveSourceMissing");
    std::ofstream(fx.root / "junk.ba2", std::ios::binary) << "not an archive";
    const auto junk = fx.service.rewriteVersion(fx.root / "junk.ba2", fx.root / "y.ba2", 8);
    REQUIRE_FALSE(junk.has_value());
    CHECK(junk.error().type == "ArchiveRewriteFailed");
    CHECK_FALSE(std::filesystem::exists(fx.root / "y.ba2"));

    const auto output = fx.root / "copy.ba2";
    std::ofstream(output, std::ios::binary) << "old";
    const auto exists = fx.service.rewriteVersion(source, output, 8);
    REQUIRE_FALSE(exists.has_value());
    CHECK(exists.error().type == "ArchiveOutputExists");
    CHECK(readBytes(output) == bytes("old"));
    const auto replaced = fx.service.rewriteVersion(source, output, 8, true);
    REQUIRE(replaced.has_value());
    CHECK(fo4::archive::read_ba2_general_file(output).version == 8);
    CHECK(readBytes(source) == before);
}
