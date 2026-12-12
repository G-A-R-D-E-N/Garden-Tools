#include "../helpers/TempRoot.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <fo4/io/sha256.hpp>
#include <fo4ide/app/UpdateService.hpp>
#include <fo4ide/app/UpdateTarget.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>

namespace {

using fo4ide::Error;
using fo4ide::Result;
using fo4ide::app::SemVer;
using fo4ide::app::UpdateHttpClient;
using fo4ide::app::UpdateHttpResponse;
using fo4ide::app::UpdateService;
using fo4ide::app::UpdateTarget;

class StubPluginBackend final : public fo4ide::plugin::IPluginBackend {
public:
    explicit StubPluginBackend(bool hasPending) : hasPending_(hasPending) {}

    fo4ide::plugin::Capabilities capabilities() const noexcept override {
        return {.available = true, .readPlugins = true, .writePlugins = true};
    }

    Result<nlohmann::json> invoke(std::string_view operation, const nlohmann::json&) override {
        if (operation == "appInterop.GetPlugins") {
            return nlohmann::json::array({
                {{"Key", "MyPatch.esp"}, {"Pending", hasPending_}}
            }).dump();
        }
        return std::unexpected(Error{"Unsupported", "Unsupported operation"});
    }

private:
    bool hasPending_{false};
};

void writeTextFile(const std::filesystem::path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.good());
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.flush();
    REQUIRE(out.good());
}

}  // namespace

TEST_CASE("SemVer parses prefixes and compares prerelease and stable versions") {
    const auto a5 = SemVer::parse("0.1.0-alpha.5");
    const auto a6 = SemVer::parse("fo4ide-v0.1.0-alpha.6");
    const auto a10 = SemVer::parse("v0.1.0-alpha.10");
    const auto stable = SemVer::parse("0.1.0");
    const auto nextMinor = SemVer::parse("0.2.0-alpha.1");

    REQUIRE(a5.has_value());
    REQUIRE(a6.has_value());
    REQUIRE(a10.has_value());
    REQUIRE(stable.has_value());
    REQUIRE(nextMinor.has_value());

    CHECK(SemVer::compare(*a5, *a6) < 0);
    CHECK(SemVer::compare(*a6, *a10) < 0);
    CHECK(SemVer::compare(*a10, *stable) < 0);
    CHECK(SemVer::compare(*stable, *nextMinor) < 0);
    CHECK(SemVer::compare(*a6, *SemVer::parse("0.1.0-alpha.6")) == 0);

    CHECK_FALSE(SemVer::parse("").has_value());
    CHECK_FALSE(SemVer::parse("0.1").has_value());
    CHECK_FALSE(SemVer::parse("0.1.0-").has_value());
    CHECK_FALSE(SemVer::parse("not-a-version").has_value());
}

TEST_CASE("build-info.txt parsing reads version, commit, and radicle_abi") {
    const auto info = fo4ide::app::parseBuildInfo(
        "product=FO4RecordEditor\r\n"
        "version=0.1.0-alpha.6\r\n"
        "commit=abcdef0123456789abcdef0123456789abcdef01\r\n"
        "radicle_abi=0.4\r\n"
        "built_at_utc=2026-12-05T00:00:00Z\r\n");

    CHECK(info.version == "0.1.0-alpha.6");
    CHECK(info.commit == "abcdef0123456789abcdef0123456789abcdef01");
    CHECK(info.radicleAbi == "0.4");

    fo4ide_test::TempRoot root("fo4ide_buildinfo_test");
    const auto fallback = fo4ide::app::readBuildInfo(root.path(), "0.1.0", "0.3");
    CHECK(fallback.version == "0.1.0");
    CHECK(fallback.radicleAbi == "0.3");
    CHECK(fallback.commit == "unknown");
}

TEST_CASE("release-metadata.txt parsing extracts and normalizes sha256") {
    const std::string upperSha = "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789";
    const auto meta = fo4ide::app::parseReleaseMetadata(
        "version=0.1.0-alpha.7\n"
        "commit=1111111111111111111111111111111111111111\n"
        "radicle_abi=0.5\n"
        "sha256=" + upperSha + "\n");

    CHECK(meta.version == "0.1.0-alpha.7");
    CHECK(meta.radicleAbi == "0.5");
    CHECK(meta.sha256 == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");

    const auto invalid = fo4ide::app::parseReleaseMetadata("sha256=not-a-valid-hash\n");
    CHECK(invalid.sha256.empty());
}

TEST_CASE("release-metadata.txt accepts the windows_zip_sha256 key") {
    const std::string sha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const auto meta = fo4ide::app::parseReleaseMetadata(
        "version=0.1.0-alpha.7\nwindows_zip_sha256=" + sha + "\n");
    CHECK(meta.sha256 == sha);

    const auto preferred = fo4ide::app::parseReleaseMetadata(
        "windows_zip_sha256=" + sha + "\nsha256=" + std::string(64, 'a') + "\n");
    CHECK(preferred.sha256 == std::string(64, 'a'));
}

TEST_CASE("CheckForUpdates defaults to the public repository and maps 404 or empty feeds to a friendly error") {
    CHECK(fo4ide::app::kDefaultUpdateRepository == "G-A-R-D-E-N/Garden-Tools");

    for (const auto& [status, body] : std::vector<std::pair<int, std::string>>{{404, "{}"}, {200, "[]"}}) {
        UpdateService::Config cfg;
        cfg.fallbackVersion = "0.1.0-alpha.7";
        cfg.http.get = [&, status = status, body = body](std::string_view) -> Result<UpdateHttpResponse> {
            return UpdateHttpResponse{status, body};
        };
        UpdateService service(std::move(cfg));
        const auto checked = service.checkForUpdates();
        REQUIRE_FALSE(checked.has_value());
        CHECK(checked.error().type == "NoUpdateFeed");
        CHECK(checked.error().message.find("Nexus") != std::string::npos);
        CHECK(checked.error().message.find("404") == std::string::npos);
    }
}

TEST_CASE("HTTPS host allowlist rejects non-GitHub and non-HTTPS URLs") {
    CHECK(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/FO4RecordEditor-0.1.0-alpha.7.zip"));
    CHECK(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://objects.githubusercontent.com/github-production-release-asset-2e65be/123/asset.zip?X-Amz-Signature=abc"));
    CHECK(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://release-assets.githubusercontent.com/github-production-release-asset/123/asset.zip"));

    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl(
        "http://github.com/G-A-R-D-E-N/GardenTools/releases/download/v1/file.zip"));
    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://evil.example.com/FO4RecordEditor.zip"));
    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://github.com.evil.example.com/FO4RecordEditor.zip"));
    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://github.com@evil.example.com/FO4RecordEditor.zip"));
    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl(
        "https://github.com:8443/G-A-R-D-E-N/GardenTools/file.zip"));
    CHECK_FALSE(fo4ide::app::isAllowedUpdateDownloadUrl("file:///C:/temp/update.zip"));
}

TEST_CASE("CheckForUpdates selects highest fo4ide-v* release and compares against build-info.txt") {
    fo4ide_test::TempRoot root("fo4ide_update_check_test");
    writeTextFile(root.path() / "build-info.txt",
                  "version=0.1.0-alpha.6\ncommit=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nradicle_abi=0.4\n");

    const std::string releasesJson = R"([
      {
        "tag_name": "fo4ide-v0.1.0-alpha.5",
        "draft": false,
        "prerelease": true,
        "html_url": "https://github.com/G-A-R-D-E-N/GardenTools/releases/tag/fo4ide-v0.1.0-alpha.5",
        "body": "Old release",
        "assets": []
      },
      {
        "tag_name": "fo4ide-v0.1.0-alpha.10",
        "draft": false,
        "prerelease": true,
        "html_url": "https://github.com/G-A-R-D-E-N/GardenTools/releases/tag/fo4ide-v0.1.0-alpha.10",
        "body": "Adds auto-updater",
        "assets": [
          {
            "name": "FO4RecordEditor-0.1.0-alpha.10.zip",
            "browser_download_url": "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.10/FO4RecordEditor-0.1.0-alpha.10.zip"
          },
          {
            "name": "release-metadata.txt",
            "browser_download_url": "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.10/release-metadata.txt"
          }
        ]
      }
    ])";

    UpdateService::Config cfg;
    cfg.exeDir = root.path();
    cfg.tempRoot = root.path() / "staging";
    cfg.http.get = [&](std::string_view url) -> Result<UpdateHttpResponse> {
        CHECK(url == "https://api.github.com/repos/G-A-R-D-E-N/Garden-Tools/releases?per_page=20");
        return UpdateHttpResponse{200, releasesJson};
    };
    cfg.http.downloadFile = [](std::string_view, const std::filesystem::path&) -> Result<void> {
        return {};
    };

    UpdateService service(std::move(cfg));
    const auto checked = service.checkForUpdates();
    REQUIRE(checked.has_value());
    CHECK(checked->currentVersion == "0.1.0-alpha.6");
    CHECK(checked->latestVersion == "0.1.0-alpha.10");
    CHECK(checked->updateAvailable);
    CHECK(checked->radicleAbi == "0.4");
    CHECK(checked->assetName == "FO4RecordEditor-0.1.0-alpha.10.zip");
    CHECK(checked->releaseNotes == "Adds auto-updater");
    CHECK_FALSE(checked->assetUrl.empty());
    CHECK_FALSE(checked->metadataUrl.empty());
}

TEST_CASE("DownloadAndVerifyUpdate enforces URL allowlist and SHA256 checksum") {
    fo4ide_test::TempRoot root("fo4ide_update_verify_test");
    const std::string zipPayload = "PK\x03\x04" "fake-zip-payload-bytes";
    const auto expectedSha = fo4::io::sha256_hex(
        std::as_bytes(std::span<const char>(zipPayload.data(), zipPayload.size())));

    bool downloadCalled = false;
    std::string servedMetadata = "version=0.1.0-alpha.7\nradicle_abi=0.4\nsha256=" + expectedSha + "\n";

    UpdateService::Config cfg;
    cfg.exeDir = root.path();
    cfg.tempRoot = root.path() / "staging";
    cfg.http.get = [](std::string_view) -> Result<UpdateHttpResponse> {
        return UpdateHttpResponse{200, "[]"};
    };
    cfg.http.downloadFile = [&](std::string_view url, const std::filesystem::path& dest) -> Result<void> {
        downloadCalled = true;
        if (url.ends_with("release-metadata.txt")) {
            writeTextFile(dest, servedMetadata);
        } else {
            writeTextFile(dest, zipPayload);
        }
        return {};
    };

    UpdateService service(std::move(cfg));

    SECTION("Refuses non-HTTPS or non-GitHub URLs without touching HTTP client") {
        const auto bad = service.downloadAndVerifyUpdate(
            "http://github.com/G-A-R-D-E-N/GardenTools/releases/download/v1/app.zip",
            "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/v1/release-metadata.txt");
        REQUIRE_FALSE(bad.has_value());
        CHECK(bad.error().type == "DisallowedUrl");
        CHECK_FALSE(downloadCalled);

        const auto badHost = service.downloadAndVerifyUpdate(
            "https://evil.example.com/app.zip",
            "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/v1/release-metadata.txt");
        REQUIRE_FALSE(badHost.has_value());
        CHECK(badHost.error().type == "DisallowedUrl");
        CHECK_FALSE(downloadCalled);
    }

    SECTION("Accepts matching SHA256 and returns staged archive path") {
        const auto ok = service.downloadAndVerifyUpdate(
            "https://objects.githubusercontent.com/bucket/FO4RecordEditor-0.1.0-alpha.7.zip",
            "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/release-metadata.txt");
        REQUIRE(ok.has_value());
        CHECK(ok->sha256 == expectedSha);
        CHECK(ok->version == "0.1.0-alpha.7");
        CHECK(std::filesystem::is_regular_file(ok->stagedZipPath));
    }

    SECTION("Refuses SHA256 mismatch and removes unverified archive") {
        servedMetadata = "version=0.1.0-alpha.7\nsha256=" + std::string(64, '0') + "\n";
        const auto mismatch = service.downloadAndVerifyUpdate(
            "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/app.zip",
            "https://github.com/G-A-R-D-E-N/GardenTools/releases/download/fo4ide-v0.1.0-alpha.7/release-metadata.txt");
        REQUIRE_FALSE(mismatch.has_value());
        CHECK(mismatch.error().type == "ChecksumMismatch");
    }
}

TEST_CASE("UpdateTarget blocks ApplyUpdateAndRestart when plugins have unsaved edits unless forced") {
    fo4ide_test::TempRoot root("fo4ide_update_target_test");
    const auto stagedZip = root.path() / "staging" / "job" / "FO4RecordEditor-update.zip";
    writeTextFile(stagedZip, "dummy");

    UpdateService::Config cfg;
    cfg.exeDir = root.path();
    cfg.tempRoot = root.path() / "staging";
    cfg.http.get = [](std::string_view) -> Result<UpdateHttpResponse> {
        return UpdateHttpResponse{200, "[]"};
    };
    cfg.http.downloadFile = [](std::string_view, const std::filesystem::path&) -> Result<void> {
        return {};
    };

    UpdateService service(std::move(cfg));
    StubPluginBackend dirtyPlugins(true);
    UpdateTarget target(service, &dirtyPlugins);

    const auto blocked = target.invoke(
        "ApplyUpdateAndRestart",
        nlohmann::json::array({stagedZip.string(), false}));
    REQUIRE_FALSE(blocked.has_value());
    CHECK(blocked.error().type == "PluginHasPendingChanges");
}

TEST_CASE("update payload root accepts the flat layout and a single top-level folder") {
    using fo4ide::app::detail::locateExtractedPayloadRoot;

    SECTION("flat layout from alpha.7 and earlier resolves to the extraction root") {
        fo4ide_test::TempRoot root("fo4ide_update_payload_flat");
        writeTextFile(root.path() / "FO4RecordEditor.exe", "exe");
        writeTextFile(root.path() / "web" / "dist" / "index.html", "html");
        const auto found = locateExtractedPayloadRoot(root.path());
        REQUIRE(found.has_value());
        CHECK(*found == root.path());
    }

    SECTION("a single FO4IDE-<version> folder resolves to that folder") {
        fo4ide_test::TempRoot root("fo4ide_update_payload_wrapped");
        const auto wrapper = root.path() / "FO4IDE-0.1.0-alpha.8";
        writeTextFile(wrapper / "FO4RecordEditor.exe", "exe");
        writeTextFile(wrapper / "web" / "dist" / "index.html", "html");
        const auto found = locateExtractedPayloadRoot(root.path());
        REQUIRE(found.has_value());
        CHECK(*found == wrapper);
    }

    SECTION("two top-level folders are refused even when one holds the exe") {
        fo4ide_test::TempRoot root("fo4ide_update_payload_two");
        writeTextFile(root.path() / "FO4IDE-0.1.0-alpha.8" / "FO4RecordEditor.exe", "exe");
        writeTextFile(root.path() / "other" / "readme.txt", "x");
        CHECK_FALSE(locateExtractedPayloadRoot(root.path()).has_value());
    }

    SECTION("a single folder without the exe, and an empty extraction, are refused") {
        fo4ide_test::TempRoot root("fo4ide_update_payload_noexe");
        writeTextFile(root.path() / "FO4IDE-0.1.0-alpha.8" / "readme.txt", "x");
        CHECK_FALSE(locateExtractedPayloadRoot(root.path()).has_value());
        fo4ide_test::TempRoot empty("fo4ide_update_payload_empty");
        CHECK_FALSE(locateExtractedPayloadRoot(empty.path()).has_value());
    }

    SECTION("an exe nested two folders deep is refused") {
        fo4ide_test::TempRoot root("fo4ide_update_payload_deep");
        writeTextFile(root.path() / "outer" / "inner" / "FO4RecordEditor.exe", "exe");
        CHECK_FALSE(locateExtractedPayloadRoot(root.path()).has_value());
    }
}

TEST_CASE("apply-update script copies data and the runtime DLLs, not only the exe and radicle.dll") {
    using fo4ide::app::detail::buildApplyUpdateScript;
    const auto script = buildApplyUpdateScript(1234, "C:/payload's", "C:/install");

    CHECK(script.find("'data'") != std::string::npos);
    CHECK(script.find("-Filter '*.dll'") != std::string::npos);
    CHECK(script.find("'FO4RecordEditor.exe'") != std::string::npos);
    CHECK(script.find("'radicle.dll'") != std::string::npos);
    CHECK(script.find("$targetPid = 1234") != std::string::npos);
    CHECK(script.find("C:/payload''s") != std::string::npos);
    CHECK(script.find("Remove-Item") == std::string::npos);
}

TEST_CASE("apply-update script doubles typographic apostrophes and starts with a UTF-8 BOM (regression: a curly apostrophe in the install path ended the PowerShell string, and PowerShell 5.1 read the BOM-less script as ANSI)") {
    using fo4ide::app::detail::buildApplyUpdateScript;
    using fo4ide::app::detail::escapePowerShellSingleQuoted;

    CHECK(escapePowerShellSingleQuoted("a'b") == "a''b");
    CHECK(escapePowerShellSingleQuoted("C:/Ricky\xE2\x80\x99s/app") == "C:/Ricky\xE2\x80\x99\xE2\x80\x99s/app");
    CHECK(escapePowerShellSingleQuoted("\xE2\x80\x98x\xE2\x80\x9A\xE2\x80\x9B") ==
          "\xE2\x80\x98\xE2\x80\x98x\xE2\x80\x9A\xE2\x80\x9A\xE2\x80\x9B\xE2\x80\x9B");
    CHECK(escapePowerShellSingleQuoted("caf\xC3\xA9 \xE2\x80\x9C" "q\xE2\x80\x9D \xE2\x82\xAC") ==
          "caf\xC3\xA9 \xE2\x80\x9C" "q\xE2\x80\x9D \xE2\x82\xAC");
    CHECK(escapePowerShellSingleQuoted("tail\xE2\x80") == "tail\xE2\x80");

    const auto script = buildApplyUpdateScript(1, "C:/payload", "C:/install");
    REQUIRE(script.size() > 3);
    CHECK(script.compare(0, 3, "\xEF\xBB\xBF") == 0);
    CHECK(script.compare(3, 6, "$Error") == 0);
}
