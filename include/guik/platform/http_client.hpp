#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/task_pool.hpp"

namespace gauderio::ui {

struct HttpRequestOptions {
    std::string user_agent{"GauderioUIKit/1.0"};
    int timeout_ms{15000};
    size_t max_memory_bytes{16u * 1024u * 1024u};
    bool follow_redirects{true};
};

struct HttpResponse {
    int status_code{0};
    std::vector<uint8_t> body;
    std::string error;

    [[nodiscard]] bool ok() const noexcept {
        return error.empty() && status_code >= 200 && status_code < 300;
    }
};

struct HttpDownloadResult {
    int status_code{0};
    uint64_t bytes_written{0};
    std::string error;
    bool cancelled{false};

    [[nodiscard]] bool ok() const noexcept {
        return !cancelled && error.empty() && status_code >= 200 && status_code < 300;
    }
};

using HttpProgressCallback = std::function<void(uint64_t downloaded_bytes, uint64_t total_bytes_or_zero)>;

/// Performs a synchronous HTTP/HTTPS GET returning bytes in memory (call from a background thread).
[[nodiscard]] HttpResponse httpGet(std::string_view url, const HttpRequestOptions& opts = {});

/// Streams an HTTP/HTTPS GET response in 64 KiB chunks directly to `dest_utf8_path`.
/// Follows CDN redirects, supports progress reporting and CancellationToken, and removes partial files on failure/cancel.
[[nodiscard]] HttpDownloadResult httpDownloadFile(std::string_view url,
                                                    const std::string& dest_utf8_path,
                                                    const HttpRequestOptions& opts = {},
                                                    HttpProgressCallback on_progress = {},
                                                    const CancellationToken* cancel = nullptr);

} // namespace gauderio::ui

namespace guik = gauderio::ui;
