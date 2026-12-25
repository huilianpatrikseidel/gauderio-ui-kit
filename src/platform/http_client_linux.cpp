#if !defined(_WIN32) && !defined(__APPLE__)

#include "guik/platform/http_client.hpp"

#ifdef GUIK_HAVE_CURL
#  include <curl/curl.h>
#endif

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace gauderio::ui {

#ifdef GUIK_HAVE_CURL

namespace {

void ensureCurlGlobalInit() {
    static std::once_flag once;
    std::call_once(once, []() { ::curl_global_init(CURL_GLOBAL_DEFAULT); });
}

void restrictCurlProtocols(CURL* curl) {
#if defined(CURLOPT_PROTOCOLS_STR)
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#elif defined(CURLOPT_PROTOCOLS)
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
#if defined(CURLOPT_REDIR_PROTOCOLS_STR)
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#elif defined(CURLOPT_REDIR_PROTOCOLS)
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
}

size_t curlMemWrite(void* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t n = size * nmemb;
    auto* ctx = static_cast<std::pair<std::vector<uint8_t>*, size_t>*>(userdata);
    if (ctx->first->size() + n > ctx->second) return 0;
    const auto* b = static_cast<const uint8_t*>(ptr);
    ctx->first->insert(ctx->first->end(), b, b + n);
    return n;
}

struct FileWriteCtx {
    std::ofstream* ofs{nullptr};
    uint64_t written{0};
    HttpProgressCallback progress;
    const CancellationToken* cancel{nullptr};
    bool write_failed{false};
};

size_t curlFileWrite(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<FileWriteCtx*>(userdata);
    if (ctx->cancel && ctx->cancel->isCancelled()) return 0;
    const size_t n = size * nmemb;
    ctx->ofs->write(static_cast<const char*>(ptr), static_cast<std::streamsize>(n));
    if (!ctx->ofs->good()) {
        ctx->write_failed = true;
        return 0;
    }
    ctx->written += n;
    return n;
}

int curlXferProgress(void* clientp, curl_off_t dltotal, curl_off_t dlnow,
                     curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    auto* ctx = static_cast<FileWriteCtx*>(clientp);
    if (ctx->cancel && ctx->cancel->isCancelled()) return 1;
    if (ctx->progress && dlnow >= 0) {
        const uint64_t tot = (dltotal > 0) ? static_cast<uint64_t>(dltotal) : 0;
        ctx->progress(static_cast<uint64_t>(dlnow), tot);
    }
    return 0;
}

} // namespace

HttpResponse httpGet(std::string_view url, const HttpRequestOptions& opts) {
    HttpResponse resp;
    ensureCurlGlobalInit();
    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.error = "curl_easy_init failed";
        return resp;
    }

    std::pair<std::vector<uint8_t>*, size_t> sink{&resp.body, opts.max_memory_bytes};
    const std::string urlStr(url);
    restrictCurlProtocols(curl);
    curl_easy_setopt(curl, CURLOPT_URL, urlStr.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
                     opts.user_agent.empty() ? "GauderioUIKit/1.0" : opts.user_agent.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(std::max(1000, opts.timeout_ms)));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, opts.follow_redirects ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlMemWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);

    const CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    resp.status_code = static_cast<int>(code);

    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
        resp.body.clear();
    } else if (resp.status_code < 200 || resp.status_code >= 300) {
        resp.error = "HTTP " + std::to_string(resp.status_code);
    }
    curl_easy_cleanup(curl);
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

    ensureCurlGlobalInit();
    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = "curl_easy_init failed";
        return res;
    }

    const std::filesystem::path fspath(std::u8string_view(
        reinterpret_cast<const char8_t*>(dest_utf8_path.data()), dest_utf8_path.size()));
    std::error_code ec;
    if (fspath.has_parent_path()) {
        std::filesystem::create_directories(fspath.parent_path(), ec);
    }

    std::ofstream ofs(fspath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        curl_easy_cleanup(curl);
        res.error = "Cannot open destination file";
        return res;
    }

    FileWriteCtx ctx{&ofs, 0, std::move(on_progress), cancel, false};
    const std::string urlStr(url);
    restrictCurlProtocols(curl);
    curl_easy_setopt(curl, CURLOPT_URL, urlStr.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
                     opts.user_agent.empty() ? "GauderioUIKit/1.0" : opts.user_agent.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(std::max(1000, opts.timeout_ms)));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, opts.follow_redirects ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlFileWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlXferProgress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);

    const CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    res.status_code = static_cast<int>(code);
    res.bytes_written = ctx.written;
    curl_easy_cleanup(curl);
    ofs.close();

    if (cancel && cancel->isCancelled()) {
        res.cancelled = true;
        std::filesystem::remove(fspath, ec);
        return res;
    }
    if (ctx.write_failed) {
        res.error = "Disk write failed";
        std::filesystem::remove(fspath, ec);
        return res;
    }
    if (rc != CURLE_OK) {
        res.error = curl_easy_strerror(rc);
        std::filesystem::remove(fspath, ec);
        return res;
    }
    if (res.status_code < 200 || res.status_code >= 300) {
        res.error = "HTTP " + std::to_string(res.status_code);
        std::filesystem::remove(fspath, ec);
    }
    return res;
}

#else

HttpResponse httpGet(std::string_view /*url*/, const HttpRequestOptions& /*opts*/) {
    HttpResponse resp;
    resp.error = "HTTP client unavailable (libcurl not linked at build time)";
    return resp;
}

HttpDownloadResult httpDownloadFile(std::string_view /*url*/,
                                    const std::string& /*dest_utf8_path*/,
                                    const HttpRequestOptions& /*opts*/,
                                    HttpProgressCallback /*on_progress*/,
                                    const CancellationToken* /*cancel*/) {
    HttpDownloadResult res;
    res.error = "HTTP client unavailable (libcurl not linked at build time)";
    return res;
}

#endif

} // namespace gauderio::ui

#endif
