#include <fo4ide/app/UpdateService.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace fo4ide::app::detail {

#if defined(_WIN32)
namespace {

constexpr std::size_t kMaxTextBytes = 8u * 1024u * 1024u;
constexpr std::size_t kMaxDownloadBytes = 512u * 1024u * 1024u;
constexpr int kMaxRedirects = 5;

std::string trimCopy(std::string_view text) {
    std::size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(start, end - start));
}

struct ParsedUrl {
    std::string host;
    std::string pathAndQuery;
};

std::optional<ParsedUrl> splitHttpsUrl(std::string_view url) {
    constexpr std::string_view kScheme = "https://";
    if (url.size() <= kScheme.size()) return std::nullopt;
    const auto rest = url.substr(kScheme.size());
    const auto delim = rest.find_first_of("/?#");
    const auto authority = delim == std::string_view::npos ? rest : rest.substr(0, delim);
    if (authority.empty()) return std::nullopt;
    std::string path = delim == std::string_view::npos ? "/" : std::string(rest.substr(delim));
    if (const auto frag = path.find('#'); frag != std::string::npos) path.erase(frag);
    return ParsedUrl{std::string(authority), std::move(path)};
}

struct WinHttpHandle {
    HINTERNET handle{nullptr};
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET h) : handle(h) {}
    ~WinHttpHandle() {
        if (handle != nullptr) WinHttpCloseHandle(handle);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    explicit operator bool() const { return handle != nullptr; }
};

std::wstring utf8ToWide(std::string_view text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed);
    return out;
}

std::string wideToUtf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::string queryHeaderUtf8(HINTERNET request, DWORD headerId) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, headerId, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
    std::wstring wide(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, headerId, WINHTTP_HEADER_NAME_BY_INDEX, wide.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    while (!wide.empty() && wide.back() == L'\0') wide.pop_back();
    return wideToUtf8(wide);
}

Result<UpdateHttpResponse> winHttpFetch(std::string_view initialUrl,
                                        bool apiMode,
                                        const std::filesystem::path* destinationFile) {
    std::string currentUrl(initialUrl);
    for (int hop = 0; hop <= kMaxRedirects; ++hop) {
        const bool allowed = apiMode
            ? isAllowedGitHubApiUrl(currentUrl)
            : isAllowedUpdateDownloadUrl(currentUrl);
        if (!allowed) {
            return std::unexpected(Error{
                "DisallowedUrl",
                "Refused URL outside GitHub HTTPS allowlist: " + currentUrl
            });
        }
        const auto parsed = splitHttpsUrl(currentUrl);
        if (!parsed) {
            return std::unexpected(Error{"DisallowedUrl", "Malformed HTTPS URL: " + currentUrl});
        }

        WinHttpHandle session(WinHttpOpen(
            L"FO4IDE-Updater/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0));
        if (!session) return std::unexpected(Error{"HttpError", "WinHttpOpen failed"});
        WinHttpSetTimeouts(session.handle, 15000, 15000, 30000, 60000);

        const auto hostW = utf8ToWide(parsed->host);
        const auto pathW = utf8ToWide(parsed->pathAndQuery);
        WinHttpHandle connect(WinHttpConnect(session.handle, hostW.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!connect) return std::unexpected(Error{"HttpError", "WinHttpConnect failed for " + parsed->host});
        WinHttpHandle request(WinHttpOpenRequest(
            connect.handle, L"GET", pathW.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!request) return std::unexpected(Error{"HttpError", "WinHttpOpenRequest failed"});

        DWORD disableRedirects = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disableRedirects, sizeof(disableRedirects));

        const wchar_t* headers = apiMode
            ? L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n"
            : L"Accept: application/octet-stream\r\n";
        if (!WinHttpSendRequest(request.handle, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(request.handle, nullptr)) {
            return std::unexpected(Error{"HttpError", "HTTPS request failed for " + currentUrl});
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (!WinHttpQueryHeaders(request.handle,
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX,
                                 &statusCode,
                                 &statusSize,
                                 WINHTTP_NO_HEADER_INDEX)) {
            return std::unexpected(Error{"HttpError", "Could not read HTTP status code"});
        }

        if (statusCode == 301 || statusCode == 302 || statusCode == 303 ||
            statusCode == 307 || statusCode == 308) {
            const auto location = trimCopy(queryHeaderUtf8(request.handle, WINHTTP_QUERY_LOCATION));
            if (location.empty()) return std::unexpected(Error{"HttpError", "Redirect response missing Location header"});
            if (hop == kMaxRedirects) return std::unexpected(Error{"HttpError", "Too many HTTP redirects"});
            currentUrl = location;
            continue;
        }

        UpdateHttpResponse response;
        response.status = static_cast<int>(statusCode);
        const std::size_t maxBytes = destinationFile ? kMaxDownloadBytes : kMaxTextBytes;
        std::ofstream outFile;
        if (destinationFile != nullptr && statusCode == 200) {
            outFile.open(*destinationFile, std::ios::binary | std::ios::trunc);
            if (!outFile) {
                return std::unexpected(Error{"IoError", "Could not create staged file: " + destinationFile->string()});
            }
        }

        std::size_t totalRead = 0;
        std::vector<char> chunk(65536);
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request.handle, &available)) {
                return std::unexpected(Error{"HttpError", "WinHttpQueryDataAvailable failed"});
            }
            if (available == 0) break;
            const DWORD toRead = static_cast<DWORD>(std::min<std::size_t>(available, chunk.size()));
            DWORD readBytes = 0;
            if (!WinHttpReadData(request.handle, chunk.data(), toRead, &readBytes)) {
                return std::unexpected(Error{"HttpError", "WinHttpReadData failed"});
            }
            if (readBytes == 0) break;
            totalRead += static_cast<std::size_t>(readBytes);
            if (totalRead > maxBytes) {
                return std::unexpected(Error{"PayloadTooLarge", "Remote update payload exceeded size limit"});
            }
            if (outFile.is_open()) {
                outFile.write(chunk.data(), static_cast<std::streamsize>(readBytes));
                if (!outFile) return std::unexpected(Error{"IoError", "Failed writing staged update file"});
            } else if (response.body.size() < kMaxTextBytes) {
                const std::size_t keep = std::min<std::size_t>(readBytes, kMaxTextBytes - response.body.size());
                response.body.append(chunk.data(), keep);
            }
        }

        if (outFile.is_open()) {
            outFile.flush();
            if (!outFile) return std::unexpected(Error{"IoError", "Failed flushing staged update file"});
        }
        return response;
    }

    return std::unexpected(Error{"HttpError", "Unexpected redirect termination"});
}

Result<void> runPowerShellSync(const std::wstring& commandLine) {
    std::vector<wchar_t> mutableCmd(commandLine.begin(), commandLine.end());
    mutableCmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return std::unexpected(Error{"ExtractFailed", "Could not start PowerShell to extract update archive"});
    }
    const DWORD waited = WaitForSingleObject(pi.hProcess, 120000);
    DWORD exitCode = 1;
    if (waited == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (waited != WAIT_OBJECT_0 || exitCode != 0) {
        return std::unexpected(Error{"ExtractFailed", "Failed to extract verified update archive"});
    }
    return {};
}

Result<void> spawnPowerShellDetached(const std::wstring& commandLine) {
    std::vector<wchar_t> mutableCmd(commandLine.begin(), commandLine.end());
    mutableCmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return std::unexpected(Error{"LaunchFailed", "Could not start detached updater script"});
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

}  // namespace
#endif

std::optional<std::filesystem::path> locateExtractedPayloadRoot(const std::filesystem::path& extractedDir) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(extractedDir / "FO4RecordEditor.exe", ec)) return extractedDir;
    std::vector<std::filesystem::path> subdirs;
    for (const auto& entry : std::filesystem::directory_iterator(extractedDir, ec)) {
        if (entry.is_directory(ec)) subdirs.push_back(entry.path());
    }
    if (subdirs.size() == 1 && std::filesystem::is_regular_file(subdirs.front() / "FO4RecordEditor.exe", ec)) {
        return subdirs.front();
    }
    return std::nullopt;
}

UpdateHttpClient platformUpdateHttpClient() {
    UpdateHttpClient client;
#if defined(_WIN32)
    client.get = [](std::string_view url) -> Result<UpdateHttpResponse> {
        return winHttpFetch(url, isAllowedGitHubApiUrl(url), nullptr);
    };
    client.downloadFile = [](std::string_view url, const std::filesystem::path& destination) -> Result<void> {
        auto response = winHttpFetch(url, false, &destination);
        if (!response) return std::unexpected(response.error());
        if (response->status != 200) {
            std::error_code ec;
            std::filesystem::remove(destination, ec);
            return std::unexpected(Error{"HttpError", "Download failed with HTTP " + std::to_string(response->status)});
        }
        return {};
    };
#else
    client.get = [](std::string_view) -> Result<UpdateHttpResponse> {
        return std::unexpected(Error{
            "UnsupportedPlatform",
            "Built-in HTTPS updater client is only bundled on Windows builds."
        });
    };
    client.downloadFile = [](std::string_view, const std::filesystem::path&) -> Result<void> {
        return std::unexpected(Error{
            "UnsupportedPlatform",
            "Built-in HTTPS updater client is only bundled on Windows builds."
        });
    };
#endif
    return client;
}

std::string escapePowerShellSingleQuoted(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '\'') {
            out += "''";
        } else if (ch == '\xE2' && i + 2 < text.size() && text[i + 1] == '\x80' &&
                   text[i + 2] >= '\x98' && text[i + 2] <= '\x9B') {
            out.append(text, i, 3);
            out.append(text, i, 3);
            i += 2;
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::string buildApplyUpdateScript(unsigned long pid,
                                   const std::filesystem::path& payloadRoot,
                                   const std::filesystem::path& installDir) {
    std::string script = "\xEF\xBB\xBF";
    script += "$ErrorActionPreference = 'Stop'\n";
    script += "$targetPid = " + std::to_string(pid) + "\n";
    script += "$sourceDir = '" + escapePowerShellSingleQuoted(payloadRoot.string()) + "'\n";
    script += "$installDir = '" + escapePowerShellSingleQuoted(installDir.string()) + "'\n";
    script +=
        "$deadline = (Get-Date).AddSeconds(30)\n"
        "while ((Get-Date) -lt $deadline) {\n"
        "  if (-not (Get-Process -Id $targetPid -ErrorAction SilentlyContinue)) { break }\n"
        "  Start-Sleep -Milliseconds 250\n"
        "}\n"
        "$items = @('FO4RecordEditor.exe', 'radicle.dll', 'web', 'sdk', 'docs', 'data', 'build-info.txt')\n"
        "$items += @(Get-ChildItem -LiteralPath $sourceDir -Filter '*.dll' -File | ForEach-Object { $_.Name })\n"
        "foreach ($name in ($items | Select-Object -Unique)) {\n"
        "  $src = Join-Path $sourceDir $name\n"
        "  if (Test-Path -LiteralPath $src) {\n"
        "    Copy-Item -LiteralPath $src -Destination $installDir -Recurse -Force\n"
        "  }\n"
        "}\n"
        "$exe = Join-Path $installDir 'FO4RecordEditor.exe'\n"
        "if (Test-Path -LiteralPath $exe -PathType Leaf) {\n"
        "  Start-Process -FilePath $exe -WorkingDirectory $installDir\n"
        "}\n";
    return script;
}

Result<UpdateApplyResult> platformApplyUpdate(const std::filesystem::path& stagedZipPath,
                                              const std::filesystem::path& exeDir,
                                              const std::function<void()>& requestShutdown) {
#if !defined(_WIN32)
    (void)stagedZipPath;
    (void)exeDir;
    (void)requestShutdown;
    return UpdateApplyResult{
        .scheduled = false,
        .unsupported = true,
        .message = "Automatic in-place update installation is only supported on packaged Windows builds. "
                   "Download and extract the release manually from GitHub.",
        .stagingDir = {},
        .scriptPath = {},
    };
#else
    std::error_code ec;
    if (exeDir.empty() || !std::filesystem::is_directory(exeDir, ec)) {
        return std::unexpected(Error{"InstallDirUnavailable", "Could not locate FO4RecordEditor install directory"});
    }

    const auto extractedDir = stagedZipPath.parent_path() / "extracted";
    std::filesystem::remove_all(extractedDir, ec);
    std::filesystem::create_directories(extractedDir, ec);
    if (ec) {
        return std::unexpected(Error{"IoError", "Could not create extraction folder: " + extractedDir.string()});
    }

    const std::string expandCmd =
        "powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
        "\"Expand-Archive -LiteralPath '" + escapePowerShellSingleQuoted(stagedZipPath.string()) +
        "' -DestinationPath '" + escapePowerShellSingleQuoted(extractedDir.string()) + "' -Force\"";
    auto extracted = runPowerShellSync(utf8ToWide(expandCmd));
    if (!extracted) return std::unexpected(extracted.error());

    const auto payloadRoot = locateExtractedPayloadRoot(extractedDir);
    if (!payloadRoot) {
        return std::unexpected(Error{
            "InvalidUpdatePackage",
            "Extracted archive did not contain FO4RecordEditor.exe"
        });
    }

    const auto scriptPath = stagedZipPath.parent_path() / "apply-update.ps1";
    const DWORD pid = GetCurrentProcessId();
    {
        std::ofstream script(scriptPath, std::ios::binary | std::ios::trunc);
        if (!script) {
            return std::unexpected(Error{"IoError", "Could not write updater script: " + scriptPath.string()});
        }
        script << buildApplyUpdateScript(pid, *payloadRoot, exeDir);
        script.flush();
        if (!script) return std::unexpected(Error{"IoError", "Failed flushing updater script"});
    }

    const std::string launchCmd =
        "powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \"" +
        scriptPath.string() + "\"";
    auto launched = spawnPowerShellDetached(utf8ToWide(launchCmd));
    if (!launched) return std::unexpected(launched.error());

    if (requestShutdown) {
        std::thread([shutdown = requestShutdown] {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            shutdown();
        }).detach();
    }

    return UpdateApplyResult{
        .scheduled = true,
        .unsupported = false,
        .message = "Update staged and installer launched. FO4RecordEditor will restart shortly.",
        .stagingDir = *payloadRoot,
        .scriptPath = scriptPath,
    };
#endif
}

}  // namespace fo4ide::app::detail
