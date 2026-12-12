#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>

namespace fo4ide::app {

inline constexpr std::string_view kDefaultUpdateRepository = "G-A-R-D-E-N/Garden-Tools";

struct SemVer {
    int major{0};
    int minor{0};
    int patch{0};
    std::vector<std::string> prerelease;

    static std::optional<SemVer> parse(std::string_view raw);
    static int compare(const SemVer& lhs, const SemVer& rhs);

    bool operator==(const SemVer& other) const = default;
    bool operator<(const SemVer& other) const { return compare(*this, other) < 0; }
};

struct BuildInfo {
    std::string version;
    std::string commit;
    std::string radicleAbi;
};

struct ReleaseMetadata {
    std::string version;
    std::string commit;
    std::string radicleAbi;
    std::string sha256;
};

struct UpdateCheckResult {
    std::string currentVersion;
    std::string latestVersion;
    bool updateAvailable{false};
    std::string releaseUrl;
    std::string releaseNotes;
    std::string assetName;
    std::string assetUrl;
    std::string metadataUrl;
    std::string radicleAbi;
    std::string currentCommit;
    std::string repository;

    nlohmann::json toJson() const;
};

struct UpdateDownloadResult {
    std::filesystem::path stagedZipPath;
    std::string sha256;
    std::string version;
    std::string radicleAbi;

    nlohmann::json toJson() const;
};

struct UpdateApplyResult {
    bool scheduled{false};
    bool unsupported{false};
    std::string message;
    std::filesystem::path stagingDir;
    std::filesystem::path scriptPath;

    nlohmann::json toJson() const;
};

struct UpdateHttpResponse {
    int status{0};
    std::string body;
};

struct UpdateHttpClient {
    std::function<Result<UpdateHttpResponse>(std::string_view url)> get;
    std::function<Result<void>(std::string_view url, const std::filesystem::path& destination)> downloadFile;
};

BuildInfo parseBuildInfo(std::string_view text);
BuildInfo readBuildInfo(const std::filesystem::path& exeDir,
                        std::string_view fallbackVersion = {},
                        std::string_view fallbackRadicleAbi = {});
ReleaseMetadata parseReleaseMetadata(std::string_view text);
bool isValidGitHubRepository(std::string_view repo);
bool isAllowedGitHubApiUrl(std::string_view url);
bool isAllowedUpdateDownloadUrl(std::string_view url);
Result<std::string> computeFileSha256(const std::filesystem::path& path);
UpdateHttpClient defaultUpdateHttpClient();

class UpdateService {
public:
    struct Config {
        std::filesystem::path exeDir;
        std::filesystem::path tempRoot;
        std::string fallbackVersion;
        std::string fallbackRadicleAbi;
        std::function<std::string()> repositoryProvider;
        std::function<void()> requestShutdown;
        UpdateHttpClient http;
    };

    explicit UpdateService(Config config);

    BuildInfo installedBuildInfo() const;
    Result<UpdateCheckResult> checkForUpdates(std::string_view repoOverride = {}) const;
    Result<UpdateDownloadResult> downloadAndVerifyUpdate(std::string_view assetUrl,
                                                         std::string_view metadataUrl) const;
    Result<UpdateApplyResult> applyUpdateAndRestart(const std::filesystem::path& stagedZipPath) const;

private:
    std::string resolveRepository(std::string_view repoOverride) const;
    std::filesystem::path stagingRoot() const;

    Config config_;
};

namespace detail {

UpdateHttpClient platformUpdateHttpClient();
std::optional<std::filesystem::path> locateExtractedPayloadRoot(const std::filesystem::path& extractedDir);
std::string escapePowerShellSingleQuoted(std::string_view text);
std::string buildApplyUpdateScript(unsigned long pid,
                                   const std::filesystem::path& payloadRoot,
                                   const std::filesystem::path& installDir);
Result<UpdateApplyResult> platformApplyUpdate(const std::filesystem::path& stagedZipPath,
                                              const std::filesystem::path& exeDir,
                                              const std::function<void()>& requestShutdown);

}  // namespace detail

}  // namespace fo4ide::app
