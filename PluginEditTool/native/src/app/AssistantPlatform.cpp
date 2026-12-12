#include <fo4ide/app/AssistantService.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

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

namespace fo4ide::app {

#if defined(_WIN32)
namespace {

constexpr std::size_t kMaxReplyBytes = 4u * 1024u * 1024u;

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

std::wstring toWide(std::string_view text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed);
    return out;
}

struct ParsedUrl {
    bool secure{true};
    std::string host;
    INTERNET_PORT port{INTERNET_DEFAULT_HTTPS_PORT};
    std::string path;
};

std::optional<ParsedUrl> parseUrl(std::string_view url) {
    ParsedUrl parsed;
    if (url.rfind("https://", 0) == 0) {
        url.remove_prefix(8);
    } else if (url.rfind("http://", 0) == 0) {
        url.remove_prefix(7);
        parsed.secure = false;
        parsed.port = INTERNET_DEFAULT_HTTP_PORT;
    } else {
        return std::nullopt;
    }
    const auto slash = url.find('/');
    auto authority = url.substr(0, slash);
    parsed.path = slash == std::string_view::npos ? "/" : std::string(url.substr(slash));
    std::string_view portPart;
    if (!authority.empty() && authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string_view::npos) return std::nullopt;
        const auto rest = authority.substr(close + 1);
        if (!rest.empty() && rest.front() != ':') return std::nullopt;
        if (!rest.empty()) portPart = rest.substr(1);
        authority = authority.substr(1, close - 1);
        if (!rest.empty() && portPart.empty()) return std::nullopt;
    } else if (const auto colon = authority.rfind(':'); colon != std::string_view::npos) {
        portPart = authority.substr(colon + 1);
        authority = authority.substr(0, colon);
        if (portPart.empty()) return std::nullopt;
    }
    if (!portPart.empty()) {
        const auto portText = std::string(portPart);
        if (portText.size() > 5 || portText.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
        const unsigned long port = std::stoul(portText);
        if (port == 0 || port > 65535) return std::nullopt;
        parsed.port = static_cast<INTERNET_PORT>(port);
    }
    if (authority.empty()) return std::nullopt;
    parsed.host = std::string(authority);
    return parsed;
}

Result<AssistantHttpResponse> winHttpPost(const AssistantHttpRequest& request) {
    const auto parsed = parseUrl(request.url);
    if (!parsed) return std::unexpected(Error{"HttpError", "The assistant provider URL is not valid."});

    WinHttpHandle session(WinHttpOpen(L"FO4IDE-Assistant/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return std::unexpected(Error{"HttpError", "WinHttpOpen failed"});
    WinHttpSetTimeouts(session.handle, 15000, 15000, 30000, 120000);

    const auto hostW = toWide(parsed->host);
    WinHttpHandle connect(WinHttpConnect(session.handle, hostW.c_str(), parsed->port, 0));
    if (!connect) return std::unexpected(Error{"HttpError", "Could not connect to " + parsed->host});
    const auto pathW = toWide(parsed->path);
    WinHttpHandle http(WinHttpOpenRequest(connect.handle, L"POST", pathW.c_str(), nullptr, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES, parsed->secure ? WINHTTP_FLAG_SECURE : 0));
    if (!http) return std::unexpected(Error{"HttpError", "WinHttpOpenRequest failed"});

    DWORD disableRedirects = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(http.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disableRedirects, sizeof(disableRedirects));

    std::string headerText;
    for (const auto& [name, value] : request.headers) headerText += name + ": " + value + "\r\n";
    const auto headersW = toWide(headerText);
    if (!WinHttpSendRequest(http.handle, headersW.c_str(), static_cast<DWORD>(-1),
                            const_cast<char*>(request.body.data()), static_cast<DWORD>(request.body.size()),
                            static_cast<DWORD>(request.body.size()), 0) ||
        !WinHttpReceiveResponse(http.handle, nullptr)) {
        return std::unexpected(Error{"HttpError", "Could not reach " + parsed->host});
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!WinHttpQueryHeaders(http.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        return std::unexpected(Error{"HttpError", "Could not read the HTTP status"});
    }

    AssistantHttpResponse response;
    response.status = static_cast<int>(statusCode);
    std::string chunk(65536, '\0');
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(http.handle, &available)) return std::unexpected(Error{"HttpError", "WinHttpQueryDataAvailable failed"});
        if (available == 0) break;
        DWORD readBytes = 0;
        const DWORD toRead = static_cast<DWORD>(std::min<std::size_t>(available, chunk.size()));
        if (!WinHttpReadData(http.handle, chunk.data(), toRead, &readBytes)) return std::unexpected(Error{"HttpError", "WinHttpReadData failed"});
        if (readBytes == 0) break;
        if (response.body.size() + readBytes > kMaxReplyBytes) return std::unexpected(Error{"PayloadTooLarge", "The provider reply was too large."});
        response.body.append(chunk.data(), readBytes);
    }
    return response;
}

}  // namespace
#endif

AssistantHttpPost platformAssistantHttpPost() {
#if defined(_WIN32)
    return winHttpPost;
#else
    return {};
#endif
}

}  // namespace fo4ide::app
