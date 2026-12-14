#if defined(_WIN32)

#include "guik/platform/http_client.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

namespace gauderio::ui {

namespace {

std::wstring utf8ToWideHttp(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

struct WinHttpRequestHandles {
    HINTERNET session{nullptr};
    HINTERNET connect{nullptr};
    HINTERNET request{nullptr};

    ~WinHttpRequestHandles() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
};

bool openWinHttpGet(std::string_view url,
                    const HttpRequestOptions& opts,
                    WinHttpRequestHandles& h,
                    int& out_status,
                    uint64_t& out_content_len,
                    std::string& out_error) {
    const std::wstring wUrl = utf8ToWideHttp(url);
    if (wUrl.empty()) {
        out_error = "Empty URL";
        return false;
    }

    std::vector<wchar_t> hostBuf(512, L'\0');
    std::vector<wchar_t> pathBuf(8192, L'\0');
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = hostBuf.data();
    uc.dwHostNameLength = static_cast<DWORD>(hostBuf.size());
    uc.lpszUrlPath = pathBuf.data();
    uc.dwUrlPathLength = static_cast<DWORD>(pathBuf.size());

    if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc)) {
        out_error = "Invalid URL";
        return false;
    }

    const std::wstring wAgent = utf8ToWideHttp(opts.user_agent.empty() ? "GauderioUIKit/1.0" : opts.user_agent);
    h.session = WinHttpOpen(wAgent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h.session) {
        out_error = "WinHttpOpen failed";
        return false;
    }

    const int to = std::max(1000, opts.timeout_ms);
    WinHttpSetTimeouts(h.session, to, to, to, to);

    if (opts.follow_redirects) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(h.session, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    } else {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(h.session, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    }

    h.connect = WinHttpConnect(h.session, hostBuf.data(), uc.nPort, 0);
    if (!h.connect) {
        out_error = "WinHttpConnect failed";
        return false;
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    h.request = WinHttpOpenRequest(h.connect, L"GET", pathBuf.data(), nullptr,
                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!h.request) {
        out_error = "WinHttpOpenRequest failed";
        return false;
    }

    if (!WinHttpSendRequest(h.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(h.request, nullptr)) {
        out_error = "WinHTTP request failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status = 0;
    DWORD statusSz = sizeof(status);
    if (WinHttpQueryHeaders(h.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSz, WINHTTP_NO_HEADER_INDEX)) {
        out_status = static_cast<int>(status);
    }

    wchar_t lenBuf[64]{};
    DWORD lenSz = sizeof(lenBuf);
    if (WinHttpQueryHeaders(h.request, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSz, WINHTTP_NO_HEADER_INDEX)) {
        out_content_len = _wcstoui64(lenBuf, nullptr, 10);
    }
    return true;
}

} // namespace

HttpResponse httpGet(std::string_view url, const HttpRequestOptions& opts) {
    HttpResponse resp;
    WinHttpRequestHandles h;
    uint64_t content_len = 0;
    if (!openWinHttpGet(url, opts, h, resp.status_code, content_len, resp.error)) {
        return resp;
    }

    if (resp.status_code >= 200 && resp.status_code < 300) {
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(h.request, &avail)) {
                resp.error = "WinHttpQueryDataAvailable failed";
                resp.body.clear();
                break;
            }
            if (avail == 0) break;
            const size_t prev = resp.body.size();
            if (prev + avail > opts.max_memory_bytes) {
                resp.error = "Response too large";
                resp.body.clear();
                break;
            }
            resp.body.resize(prev + avail);
            DWORD readBytes = 0;
            if (!WinHttpReadData(h.request, resp.body.data() + prev, avail, &readBytes)) {
                resp.body.resize(prev);
                resp.error = "WinHttpReadData failed";
                break;
            }
            resp.body.resize(prev + readBytes);
        }
    } else {
        resp.error = "HTTP " + std::to_string(resp.status_code);
    }
    return resp;
}

HttpDownloadResult httpDownloadFile(std::string_view url,
                                    const std::string& dest_utf8_path,
                                    const HttpRequestOptions& opts,
                                    HttpProgressCallback on_progress,
                                    const CancellationToken* cancel) {
    HttpDownloadResult res;
    if (dest_utf8_path.empty()) {
        res.error = "Empty destination path";
        return res;
    }
    if (cancel && cancel->isCancelled()) {
        res.cancelled = true;
        return res;
    }

    const std::filesystem::path fspath(std::u8string_view(
        reinterpret_cast<const char8_t*>(dest_utf8_path.data()), dest_utf8_path.size()));
    std::error_code ec;
    if (fspath.has_parent_path()) {
        std::filesystem::create_directories(fspath.parent_path(), ec);
    }

    WinHttpRequestHandles h;
    uint64_t total_len = 0;
    if (!openWinHttpGet(url, opts, h, res.status_code, total_len, res.error)) {
        return res;
    }
    if (res.status_code < 200 || res.status_code >= 300) {
        res.error = "HTTP " + std::to_string(res.status_code);
        return res;
    }

    std::ofstream ofs(fspath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        res.error = "Cannot open destination file";
        return res;
    }

    std::vector<uint8_t> chunk(65536u);
    for (;;) {
        if (cancel && cancel->isCancelled()) {
            res.cancelled = true;
            break;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.request, &avail)) {
            res.error = "WinHttpQueryDataAvailable failed";
            break;
        }
        if (avail == 0) break;

        DWORD remaining = avail;
        while (remaining > 0) {
            if (cancel && cancel->isCancelled()) {
                res.cancelled = true;
                break;
            }
            const DWORD want = std::min<DWORD>(remaining, static_cast<DWORD>(chunk.size()));
            DWORD readBytes = 0;
            if (!WinHttpReadData(h.request, chunk.data(), want, &readBytes)) {
                res.error = "WinHttpReadData failed";
                break;
            }
            if (readBytes == 0) break;
            ofs.write(reinterpret_cast<const char*>(chunk.data()), static_cast<std::streamsize>(readBytes));
            if (!ofs.good()) {
                res.error = "Disk write failed";
                break;
            }
            res.bytes_written += readBytes;
            remaining -= readBytes;
            if (on_progress) {
                on_progress(res.bytes_written, total_len);
            }
        }
        if (res.cancelled || !res.error.empty()) break;
    }

    ofs.close();
    if (res.cancelled || !res.error.empty()) {
        std::filesystem::remove(fspath, ec);
    }
    return res;
}

} // namespace gauderio::ui

#endif
