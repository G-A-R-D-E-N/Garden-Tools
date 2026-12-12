#include <fo4ide/app/UpdateService.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/io/sha256.hpp>

namespace fo4ide::app {
namespace {

constexpr std::size_t kMaxDownloadBytes = 512u * 1024u * 1024u;
constexpr const char* kNoUpdateFeedMessage =
    "No update feed is available; check the Nexus page for new versions.";

std::string trimCopy(std::string_view text) {
    std::size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(start, end - start));
}

std::string toLowerAscii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool isAllDigits(std::string_view text) {
    if (text.empty()) return false;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') return false;
    }
    return true;
}

bool parseNonNegativeInt(std::string_view text, int& out) {
    if (!isAllDigits(text)) return false;
    std::int64_t value = 0;
    for (const char ch : text) {
        value = value * 10 + (ch - '0');
        if (value > std::numeric_limits<int>::max()) return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool isHex64(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char ch : text) {
        if (!std::isxdigit(static_cast<unsigned char>(ch))) return false;
    }
    return true;
}

bool isValidPrereleaseId(std::string_view id) {
    if (id.empty()) return false;
    for (const char ch : id) {
        const auto uch = static_cast<unsigned char>(ch);
        if (ch != '-' && !std::isalnum(uch)) return false;
    }
    return true;
}

int compareNumericStrings(std::string_view lhs, std::string_view rhs) {
    while (lhs.size() > 1 && lhs.front() == '0') lhs.remove_prefix(1);
    while (rhs.size() > 1 && rhs.front() == '0') rhs.remove_prefix(1);
    if (lhs.size() != rhs.size()) return lhs.size() < rhs.size() ? -1 : 1;
    if (lhs == rhs) return 0;
    return lhs < rhs ? -1 : 1;
}

struct ParsedHttpsUrl {
    std::string host;
    std::string pathAndQuery;
};

std::optional<ParsedHttpsUrl> parseStrictHttpsUrl(std::string_view url) {
    constexpr std::string_view kScheme = "https://";
    if (url.size() <= kScheme.size()) return std::nullopt;
    if (toLowerAscii(url.substr(0, kScheme.size())) != kScheme) return std::nullopt;
    for (const char ch : url) {
        const auto uch = static_cast<unsigned char>(ch);
        if (uch <= 0x20u || uch == 0x7Fu) return std::nullopt;
    }
    const auto rest = url.substr(kScheme.size());
    const auto delim = rest.find_first_of("/?#");
    const auto authority = delim == std::string_view::npos ? rest : rest.substr(0, delim);
    if (authority.empty()) return std::nullopt;
    if (authority.find('@') != std::string_view::npos ||
        authority.find(':') != std::string_view::npos ||
        authority.find('\\') != std::string_view::npos) {
        return std::nullopt;
    }
    std::string path = delim == std::string_view::npos ? "/" : std::string(rest.substr(delim));
    if (path.empty() || path.front() != '/') return std::nullopt;
    if (const auto fragment = path.find('#'); fragment != std::string::npos) path.erase(fragment);
    return ParsedHttpsUrl{toLowerAscii(authority), std::move(path)};
}

std::string uniqueStagingName() {
    static std::atomic<std::uint64_t> counter{0};
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto seq = counter.fetch_add(1, std::memory_order_relaxed);
    return "fo4ide-update-" + std::to_string(now) + "-" + std::to_string(seq);
}

bool isPathWithinRoot(const std::filesystem::path& candidate, const std::filesystem::path& root) {
    std::error_code ec;
    const auto canonRoot = std::filesystem::weakly_canonical(root, ec);
    if (ec || canonRoot.empty()) return false;
    const auto canonCandidate = std::filesystem::weakly_canonical(candidate, ec);
    if (ec || canonCandidate.empty()) return false;
    auto rootIt = canonRoot.begin();
    auto candIt = canonCandidate.begin();
    for (; rootIt != canonRoot.end(); ++rootIt, ++candIt) {
        if (candIt == canonCandidate.end() || *rootIt != *candIt) return false;
    }
    return candIt != canonCandidate.end();
}

}  // namespace

std::optional<SemVer> SemVer::parse(std::string_view raw) {
    std::string text = trimCopy(raw);
    if (text.empty()) return std::nullopt;

    if (text.starts_with("fo4ide-v") || text.starts_with("fo4ide-V")) {
        text.erase(0, 8);
    } else if (text.starts_with("fo4ide-")) {
        text.erase(0, 7);
    } else if (text.front() == 'v' || text.front() == 'V') {
        text.erase(0, 1);
    }

    if (const auto plus = text.find('+'); plus != std::string::npos) text.erase(plus);
    if (text.empty()) return std::nullopt;

    std::string_view core(text);
    std::string_view pre;
    bool hasPre = false;
    if (const auto dash = core.find('-'); dash != std::string_view::npos) {
        pre = core.substr(dash + 1);
        core = core.substr(0, dash);
        hasPre = true;
        if (pre.empty()) return std::nullopt;
    }

    const auto dot1 = core.find('.');
    if (dot1 == std::string_view::npos) return std::nullopt;
    const auto dot2 = core.find('.', dot1 + 1);
    if (dot2 == std::string_view::npos) return std::nullopt;
    if (core.find('.', dot2 + 1) != std::string_view::npos) return std::nullopt;

    SemVer ver;
    if (!parseNonNegativeInt(core.substr(0, dot1), ver.major) ||
        !parseNonNegativeInt(core.substr(dot1 + 1, dot2 - dot1 - 1), ver.minor) ||
        !parseNonNegativeInt(core.substr(dot2 + 1), ver.patch)) {
        return std::nullopt;
    }

    if (hasPre) {
        std::size_t pos = 0;
        while (pos <= pre.size()) {
            const auto next = pre.find('.', pos);
            const auto part = next == std::string_view::npos ? pre.substr(pos) : pre.substr(pos, next - pos);
            if (!isValidPrereleaseId(part)) return std::nullopt;
            ver.prerelease.emplace_back(part);
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
    }

    return ver;
}

int SemVer::compare(const SemVer& lhs, const SemVer& rhs) {
    if (lhs.major != rhs.major) return lhs.major < rhs.major ? -1 : 1;
    if (lhs.minor != rhs.minor) return lhs.minor < rhs.minor ? -1 : 1;
    if (lhs.patch != rhs.patch) return lhs.patch < rhs.patch ? -1 : 1;

    const bool lhsPre = !lhs.prerelease.empty();
    const bool rhsPre = !rhs.prerelease.empty();
    if (!lhsPre && !rhsPre) return 0;
    if (!lhsPre && rhsPre) return 1;
    if (lhsPre && !rhsPre) return -1;

    const std::size_t count = std::min(lhs.prerelease.size(), rhs.prerelease.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = lhs.prerelease[i];
        const auto& b = rhs.prerelease[i];
        if (a == b) continue;
        const bool aNum = isAllDigits(a);
        const bool bNum = isAllDigits(b);
        if (aNum && bNum) return compareNumericStrings(a, b);
        if (aNum != bNum) return aNum ? -1 : 1;
        return a < b ? -1 : 1;
    }
    if (lhs.prerelease.size() == rhs.prerelease.size()) return 0;
    return lhs.prerelease.size() < rhs.prerelease.size() ? -1 : 1;
}

nlohmann::json UpdateCheckResult::toJson() const {
    return nlohmann::json{
        {"currentVersion", currentVersion},
        {"latestVersion", latestVersion},
        {"updateAvailable", updateAvailable},
        {"releaseUrl", releaseUrl},
        {"releaseNotes", releaseNotes},
        {"assetName", assetName},
        {"assetUrl", assetUrl},
        {"metadataUrl", metadataUrl},
        {"radicleAbi", radicleAbi},
        {"currentCommit", currentCommit},
        {"repository", repository},
    };
}

nlohmann::json UpdateDownloadResult::toJson() const {
    return nlohmann::json{
        {"stagedZipPath", stagedZipPath.string()},
        {"sha256", sha256},
        {"version", version},
        {"radicleAbi", radicleAbi},
    };
}

nlohmann::json UpdateApplyResult::toJson() const {
    return nlohmann::json{
        {"scheduled", scheduled},
        {"unsupported", unsupported},
        {"message", message},
        {"stagingDir", stagingDir.string()},
        {"scriptPath", scriptPath.string()},
    };
}

BuildInfo parseBuildInfo(std::string_view text) {
    BuildInfo info;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto nl = text.find('\n', pos);
        const auto line = nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = nl == std::string_view::npos ? text.size() : nl + 1;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const auto key = trimCopy(line.substr(0, eq));
        const auto val = trimCopy(line.substr(eq + 1));
        if (key == "version") info.version = val;
        else if (key == "commit") info.commit = val;
        else if (key == "radicle_abi") info.radicleAbi = val;
    }
    return info;
}

BuildInfo readBuildInfo(const std::filesystem::path& exeDir,
                        std::string_view fallbackVersion,
                        std::string_view fallbackRadicleAbi) {
    BuildInfo info;
    if (!exeDir.empty()) {
        std::ifstream file(exeDir / "build-info.txt", std::ios::binary);
        if (file) {
            std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            info = parseBuildInfo(content);
        }
    }
    if (info.version.empty() || info.version == "unknown") info.version = std::string(fallbackVersion);
    if (info.radicleAbi.empty() || info.radicleAbi == "unknown") info.radicleAbi = std::string(fallbackRadicleAbi);
    if (info.commit.empty()) info.commit = "unknown";
    return info;
}

ReleaseMetadata parseReleaseMetadata(std::string_view text) {
    ReleaseMetadata meta;
    std::string fallbackSha;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto nl = text.find('\n', pos);
        const auto line = nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = nl == std::string_view::npos ? text.size() : nl + 1;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const auto key = toLowerAscii(trimCopy(line.substr(0, eq)));
        const auto val = trimCopy(line.substr(eq + 1));
        if (key == "version") meta.version = val;
        else if (key == "commit") meta.commit = val;
        else if (key == "radicle_abi") meta.radicleAbi = val;
        else if (key == "sha256") {
            const auto lower = toLowerAscii(val);
            if (isHex64(lower)) meta.sha256 = lower;
        } else if ((key == "zip_sha256" || key == "windows_zip_sha256") && fallbackSha.empty()) {
            const auto lower = toLowerAscii(val);
            if (isHex64(lower)) fallbackSha = lower;
        }
    }
    if (meta.sha256.empty() && !fallbackSha.empty()) meta.sha256 = std::move(fallbackSha);
    return meta;
}

bool isValidGitHubRepository(std::string_view repo) {
    const auto trimmed = trimCopy(repo);
    const auto slash = trimmed.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= trimmed.size() ||
        trimmed.find('/', slash + 1) != std::string::npos ||
        trimmed.find("..") != std::string::npos) {
        return false;
    }
    for (const char ch : trimmed) {
        const auto uch = static_cast<unsigned char>(ch);
        if (ch != '/' && ch != '-' && ch != '_' && ch != '.' && !std::isalnum(uch)) return false;
    }
    return true;
}

bool isAllowedGitHubApiUrl(std::string_view url) {
    const auto parsed = parseStrictHttpsUrl(url);
    return parsed.has_value() && parsed->host == "api.github.com";
}

bool isAllowedUpdateDownloadUrl(std::string_view url) {
    const auto parsed = parseStrictHttpsUrl(url);
    if (!parsed) return false;
    return parsed->host == "github.com" ||
           parsed->host == "objects.githubusercontent.com" ||
           parsed->host == "release-assets.githubusercontent.com";
}

Result<std::string> computeFileSha256(const std::filesystem::path& path) {
    std::error_code ec;
    const auto fileSize = std::filesystem::file_size(path, ec);
    if (ec) return std::unexpected(Error{"IoError", "Could not inspect file for SHA256: " + path.string()});
    if (fileSize > kMaxDownloadBytes) {
        return std::unexpected(Error{"PayloadTooLarge", "File exceeds maximum allowed update size"});
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::unexpected(Error{"IoError", "Could not open file for SHA256: " + path.string()});
    std::vector<std::byte> bytes(static_cast<std::size_t>(fileSize));
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
            return std::unexpected(Error{"IoError", "Could not read full file for SHA256: " + path.string()});
        }
    }
    return fo4::io::sha256_hex(std::span<const std::byte>(bytes));
}

UpdateHttpClient defaultUpdateHttpClient() {
    return detail::platformUpdateHttpClient();
}

UpdateService::UpdateService(Config config) : config_(std::move(config)) {
    if (!config_.http.get || !config_.http.downloadFile) {
        auto fallback = defaultUpdateHttpClient();
        if (!config_.http.get) config_.http.get = std::move(fallback.get);
        if (!config_.http.downloadFile) config_.http.downloadFile = std::move(fallback.downloadFile);
    }
}

BuildInfo UpdateService::installedBuildInfo() const {
    return readBuildInfo(config_.exeDir, config_.fallbackVersion, config_.fallbackRadicleAbi);
}

std::string UpdateService::resolveRepository(std::string_view repoOverride) const {
    std::string repo = trimCopy(repoOverride);
    if (repo.empty() && config_.repositoryProvider) repo = trimCopy(config_.repositoryProvider());
    if (repo.empty()) repo = std::string(kDefaultUpdateRepository);
    return repo;
}

std::filesystem::path UpdateService::stagingRoot() const {
    if (!config_.tempRoot.empty()) return config_.tempRoot;
    return std::filesystem::temp_directory_path() / "fo4ide-updater";
}

Result<UpdateCheckResult> UpdateService::checkForUpdates(std::string_view repoOverride) const {
    const auto repo = resolveRepository(repoOverride);
    if (!isValidGitHubRepository(repo)) {
        return std::unexpected(Error{"InvalidRepository", "Invalid GitHub repository setting: " + repo});
    }

    const auto apiUrl = "https://api.github.com/repos/" + repo + "/releases?per_page=20";
    if (!isAllowedGitHubApiUrl(apiUrl)) {
        return std::unexpected(Error{"DisallowedUrl", "Refused non-GitHub API URL: " + apiUrl});
    }

    const auto installed = installedBuildInfo();
    auto response = config_.http.get(apiUrl);
    if (!response) return std::unexpected(response.error());
    if (response->status == 404) {
        return std::unexpected(Error{"NoUpdateFeed", kNoUpdateFeedMessage});
    }
    if (response->status != 200) {
        return std::unexpected(Error{
            "HttpError",
            "GitHub Releases API returned HTTP " + std::to_string(response->status)
        });
    }

    nlohmann::json releases;
    try {
        releases = nlohmann::json::parse(response->body);
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ParseError", std::string("Invalid GitHub Releases JSON: ") + ex.what()});
    }
    if (!releases.is_array()) {
        return std::unexpected(Error{"ParseError", "GitHub Releases API response was not a JSON array"});
    }

    if (releases.empty()) {
        return std::unexpected(Error{"NoUpdateFeed", kNoUpdateFeedMessage});
    }

    struct Candidate {
        SemVer semver;
        std::string versionText;
        bool matchesPrefix{false};
        const nlohmann::json* release{nullptr};
        std::string assetName;
        std::string assetUrl;
        std::string metadataUrl;
    };

    std::optional<Candidate> best;
    for (const auto& rel : releases) {
        if (!rel.is_object() || rel.value("draft", false)) continue;
        const auto tag = rel.value("tag_name", std::string{});
        const bool prefixMatch = tag.starts_with("fo4ide-v");
        const auto parsedVer = SemVer::parse(tag);
        if (!parsedVer) continue;

        std::string zipName;
        std::string zipUrl;
        std::string metaUrl;
        if (const auto assetsIt = rel.find("assets"); assetsIt != rel.end() && assetsIt->is_array()) {
            for (const auto& asset : *assetsIt) {
                if (!asset.is_object()) continue;
                const auto name = asset.value("name", std::string{});
                const auto url = asset.value("browser_download_url", std::string{});
                if (name == "release-metadata.txt") {
                    metaUrl = url;
                } else if (name.ends_with(".zip") &&
                           (zipName.empty() || name.starts_with("FO4RecordEditor-"))) {
                    zipName = name;
                    zipUrl = url;
                }
            }
        }

        if (!prefixMatch && zipName.empty()) continue;

        std::string normalizedVersion = tag;
        if (normalizedVersion.starts_with("fo4ide-v")) normalizedVersion.erase(0, 8);
        else if (normalizedVersion.starts_with("v") || normalizedVersion.starts_with("V")) normalizedVersion.erase(0, 1);

        const bool better = !best.has_value() ||
                            (prefixMatch && !best->matchesPrefix) ||
                            (prefixMatch == best->matchesPrefix && SemVer::compare(best->semver, *parsedVer) < 0);
        if (better) {
            best = Candidate{
                *parsedVer,
                std::move(normalizedVersion),
                prefixMatch,
                &rel,
                std::move(zipName),
                std::move(zipUrl),
                std::move(metaUrl),
            };
        }
    }

    UpdateCheckResult out;
    out.currentVersion = installed.version;
    out.currentCommit = installed.commit;
    out.radicleAbi = installed.radicleAbi;
    out.repository = repo;

    if (!best) {
        out.latestVersion = installed.version;
        out.updateAvailable = false;
        return out;
    }

    out.latestVersion = best->versionText;
    out.releaseUrl = best->release->value("html_url", std::string{});
    out.releaseNotes = best->release->value("body", std::string{});
    out.assetName = best->assetName;
    out.assetUrl = best->assetUrl;
    out.metadataUrl = best->metadataUrl;

    const auto currentVer = SemVer::parse(installed.version);
    if (currentVer) {
        out.updateAvailable = SemVer::compare(*currentVer, best->semver) < 0;
    } else {
        out.updateAvailable = !out.latestVersion.empty() && out.latestVersion != installed.version;
    }
    return out;
}

Result<UpdateDownloadResult> UpdateService::downloadAndVerifyUpdate(std::string_view assetUrl,
                                                                    std::string_view metadataUrl) const {
    if (!isAllowedUpdateDownloadUrl(assetUrl)) {
        return std::unexpected(Error{
            "DisallowedUrl",
            "Update asset URL must be HTTPS on github.com or objects.githubusercontent.com"
        });
    }
    if (!isAllowedUpdateDownloadUrl(metadataUrl)) {
        return std::unexpected(Error{
            "DisallowedUrl",
            "Update metadata URL must be HTTPS on github.com or objects.githubusercontent.com"
        });
    }

    const auto stageDir = stagingRoot() / uniqueStagingName();
    std::error_code ec;
    std::filesystem::create_directories(stageDir, ec);
    if (ec) {
        return std::unexpected(Error{"IoError", "Could not create update staging directory: " + stageDir.string()});
    }

    const auto metaPath = stageDir / "release-metadata.txt";
    auto metaDownload = config_.http.downloadFile(metadataUrl, metaPath);
    if (!metaDownload) {
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(metaDownload.error());
    }

    std::ifstream metaStream(metaPath, std::ios::binary);
    if (!metaStream) {
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(Error{"IoError", "Could not read downloaded release-metadata.txt"});
    }
    const std::string metaText((std::istreambuf_iterator<char>(metaStream)), std::istreambuf_iterator<char>());
    metaStream.close();

    const auto metadata = parseReleaseMetadata(metaText);
    if (metadata.sha256.empty()) {
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(Error{
            "MissingChecksum",
            "release-metadata.txt did not contain a valid 64-character sha256= checksum"
        });
    }

    const auto zipPath = stageDir / "FO4RecordEditor-update.zip";
    auto zipDownload = config_.http.downloadFile(assetUrl, zipPath);
    if (!zipDownload) {
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(zipDownload.error());
    }

    auto actualSha = computeFileSha256(zipPath);
    if (!actualSha) {
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(actualSha.error());
    }

    if (*actualSha != metadata.sha256) {
        std::filesystem::remove(zipPath, ec);
        std::filesystem::remove_all(stageDir, ec);
        return std::unexpected(Error{
            "ChecksumMismatch",
            "Downloaded archive SHA256 (" + *actualSha + ") does not match release-metadata.txt (" +
                metadata.sha256 + ")"
        });
    }

    return UpdateDownloadResult{
        .stagedZipPath = zipPath,
        .sha256 = *actualSha,
        .version = metadata.version,
        .radicleAbi = metadata.radicleAbi,
    };
}

Result<UpdateApplyResult> UpdateService::applyUpdateAndRestart(const std::filesystem::path& stagedZipPath) const {
    if (stagedZipPath.empty()) {
        return std::unexpected(Error{"InvalidArgument", "stagedZipPath is required"});
    }
    std::error_code ec;
    if (!isPathWithinRoot(stagedZipPath, stagingRoot()) ||
        !std::filesystem::is_regular_file(stagedZipPath, ec)) {
        return std::unexpected(Error{
            "InvalidPath",
            "Staged update archive must be a verified file inside the updater staging directory"
        });
    }
    return detail::platformApplyUpdate(stagedZipPath, config_.exeDir, config_.requestShutdown);
}

}  // namespace fo4ide::app
