#if !defined(_WIN32) && !defined(__APPLE__)

#include "thumbnail_provider_internal.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <poll.h>
#include <signal.h>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace gauderio::ui::thumb_detail {

namespace {

constexpr int kMaxConcurrentVideoDecodes = 2;
constexpr int kVideoThumbTimeoutMs = 8000;
constexpr size_t kMaxSubprocessThumbBytes = 32u * 1024u * 1024u;
constexpr int32_t kFreeDesktopMaxRequestDim = 512;

class VideoDecodeSlot {
public:
    VideoDecodeSlot() {
        std::unique_lock lock(s_mutex_);
        s_cv_.wait(lock, []() { return s_active_ < kMaxConcurrentVideoDecodes; });
        ++s_active_;
    }
    ~VideoDecodeSlot() {
        {
            std::lock_guard lock(s_mutex_);
            --s_active_;
        }
        s_cv_.notify_one();
    }
    VideoDecodeSlot(const VideoDecodeSlot&) = delete;
    VideoDecodeSlot& operator=(const VideoDecodeSlot&) = delete;

private:
    static inline std::mutex s_mutex_;
    static inline std::condition_variable s_cv_;
    static inline int s_active_{0};
};

std::string findInPath(const char* name) {
    const char* path_env = std::getenv("PATH");
    if (!path_env || !*path_env) return {};
    std::string_view p(path_env);
    while (!p.empty()) {
        const size_t colon = p.find(':');
        const std::string_view dir = (colon == std::string_view::npos) ? p : p.substr(0, colon);
        if (!dir.empty()) {
            std::string cand(dir);
            if (cand.back() != '/') cand.push_back('/');
            cand += name;
            if (::access(cand.c_str(), X_OK) == 0) return cand;
        }
        if (colon == std::string_view::npos) break;
        p.remove_prefix(colon + 1);
    }
    return {};
}

std::string md5Hex(std::string_view input) {
    static constexpr std::array<uint32_t, 64> kS = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
    };
    static constexpr std::array<uint32_t, 64> kK = {
        0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
        0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
        0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
        0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
        0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
        0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
        0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
        0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
        0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
        0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
        0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
        0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
        0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
        0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
        0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
        0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
    };

    std::vector<uint8_t> msg(input.begin(), input.end());
    const uint64_t bit_len = static_cast<uint64_t>(msg.size()) * 8ull;
    msg.push_back(0x80u);
    while ((msg.size() % 64u) != 56u) msg.push_back(0x00u);
    for (int i = 0; i < 8; ++i) msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFFu));

    uint32_t a0 = 0x67452301u, b0 = 0xefcdab89u, c0 = 0x98badcfeu, d0 = 0x10325476u;
    auto rotl = [](uint32_t x, uint32_t n) -> uint32_t { return (x << n) | (x >> (32u - n)); };
    for (size_t offset = 0; offset < msg.size(); offset += 64u) {
        uint32_t M[16];
        for (int j = 0; j < 16; ++j) {
            const size_t idx = offset + static_cast<size_t>(j) * 4u;
            M[j] = static_cast<uint32_t>(msg[idx + 0]) |
                   (static_cast<uint32_t>(msg[idx + 1]) << 8) |
                   (static_cast<uint32_t>(msg[idx + 2]) << 16) |
                   (static_cast<uint32_t>(msg[idx + 3]) << 24);
        }
        uint32_t A = a0, B = b0, C = c0, D = d0;
        for (uint32_t i = 0; i < 64u; ++i) {
            uint32_t F = 0, g = 0;
            if (i < 16u) { F = (B & C) | ((~B) & D); g = i; }
            else if (i < 32u) { F = (D & B) | ((~D) & C); g = (5u * i + 1u) % 16u; }
            else if (i < 48u) { F = B ^ C ^ D; g = (3u * i + 5u) % 16u; }
            else { F = C ^ (B | (~D)); g = (7u * i) % 16u; }
            F += A + kK[i] + M[g];
            A = D; D = C; C = B; B += rotl(F, kS[i]);
        }
        a0 += A; b0 += B; c0 += C; d0 += D;
    }

    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex(32, '0');
    const uint32_t words[4] = {a0, b0, c0, d0};
    for (int w = 0; w < 4; ++w) {
        for (int b = 0; b < 4; ++b) {
            const uint8_t byte = static_cast<uint8_t>((words[w] >> (b * 8)) & 0xFFu);
            hex[static_cast<size_t>(w * 8 + b * 2)] = kHex[(byte >> 4) & 0x0Fu];
            hex[static_cast<size_t>(w * 8 + b * 2 + 1)] = kHex[byte & 0x0Fu];
        }
    }
    return hex;
}

std::string pathToFileUri(std::string_view abs_path) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string uri = "file://";
    uri.reserve(7 + abs_path.size() + 16);
    for (unsigned char c : abs_path) {
        const bool unreserved =
            (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' ||
            c == '_' || c == '~' || c == '/';
        if (unreserved) uri.push_back(static_cast<char>(c));
        else {
            uri.push_back('%');
            uri.push_back(kHex[(c >> 4) & 0x0Fu]);
            uri.push_back(kHex[c & 0x0Fu]);
        }
    }
    return uri;
}

uint32_t readBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

bool readPngThumbMtime(const std::string& png_path, int64_t* out_mtime) {
    std::ifstream in(png_path, std::ios::binary);
    if (!in.is_open()) return false;
    uint8_t sig[8] = {};
    if (!in.read(reinterpret_cast<char*>(sig), 8)) return false;
    static constexpr uint8_t kPngSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (std::memcmp(sig, kPngSig, 8) != 0) return false;
    for (int i = 0; i < 64; ++i) {
        uint8_t hdr[8] = {};
        if (!in.read(reinterpret_cast<char*>(hdr), 8)) break;
        const uint32_t len = readBE32(hdr);
        const char* type = reinterpret_cast<const char*>(hdr + 4);
        if (std::memcmp(type, "IDAT", 4) == 0 || std::memcmp(type, "IEND", 4) == 0) break;
        if (std::memcmp(type, "tEXt", 4) == 0 && len > 13 && len < 4096) {
            std::string data(len, '\0');
            if (!in.read(data.data(), static_cast<std::streamsize>(len))) break;
            in.seekg(4, std::ios::cur);
            const size_t nul = data.find('\0');
            if (nul != std::string::npos && data.substr(0, nul) == "Thumb::MTime") {
                char* endp = nullptr;
                const long long v = std::strtoll(data.c_str() + nul + 1, &endp, 10);
                if (endp != data.c_str() + nul + 1) {
                    *out_mtime = static_cast<int64_t>(v);
                    return true;
                }
            }
            continue;
        }
        if (len > 16u * 1024u * 1024u) break;
        in.seekg(static_cast<std::streamoff>(len) + 4, std::ios::cur);
    }
    return false;
}

RgbaImage readFreeDesktopThumbnail(std::string_view path_utf8, int32_t max_w, int32_t max_h) {
    if (max_w > kFreeDesktopMaxRequestDim || max_h > kFreeDesktopMaxRequestDim) return {};
    std::string cache_root;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        cache_root = std::string(xdg) + "/thumbnails";
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        cache_root = std::string(home) + "/.cache/thumbnails";
    }
    if (cache_root.empty()) return {};

    const std::string p(path_utf8);
    struct stat src_st{};
    if (::stat(p.c_str(), &src_st) != 0) return {};
    const int64_t src_mtime = static_cast<int64_t>(src_st.st_mtime);

    std::error_code ec;
    const auto abs_path = std::filesystem::absolute(p, ec).string();
    std::vector<std::string> uris = {pathToFileUri(abs_path)};
    const auto canon = std::filesystem::weakly_canonical(abs_path, ec).string();
    if (!ec && !canon.empty() && canon != abs_path) uris.push_back(pathToFileUri(canon));

    for (const auto& uri : uris) {
        const std::string hash = md5Hex(uri);
        for (const char* tier : {"large", "normal"}) {
            const std::string cand = cache_root + "/" + tier + "/" + hash + ".png";
            struct stat cache_st{};
            if (::stat(cand.c_str(), &cache_st) != 0) continue;
            int64_t thumb_mtime = 0;
            if (readPngThumbMtime(cand, &thumb_mtime)) {
                if (thumb_mtime != src_mtime) continue;
            } else if (static_cast<int64_t>(cache_st.st_mtime) < src_mtime) {
                continue;
            }
            const auto bytes = readAllFileBytes(cand, kMaxSubprocessThumbBytes);
            if (auto img = decodeImageMemory(bytes.data(), bytes.size(), false); img.valid()) {
                return img.scaledToFit(max_w, max_h);
            }
        }
    }
    return {};
}

std::string runCaptureStdout(const std::string& exe, const std::vector<std::string>& args, int timeout_ms) {
    int pipefd[2];
    if (::pipe(pipefd) != 0) return {};
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return {};
    }
    if (pid == 0) {
        ::dup2(pipefd[1], STDOUT_FILENO);
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char*>(exe.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execv(exe.c_str(), argv.data());
        ::_exit(127);
    }
    ::close(pipefd[1]);
    ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);

    std::string out;
    uint8_t buf[16384];
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    bool eof = false;
    while (!eof) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline || out.size() > kMaxSubprocessThumbBytes) {
            ::kill(pid, SIGKILL);
            break;
        }
        const int rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd{pipefd[0], POLLIN, 0};
        const int pr = ::poll(&pfd, 1, std::min(rem, 50));
        if (pr > 0) {
            const ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
            if (n > 0) out.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
            else if (n == 0) eof = true;
        }
    }
    ::close(pipefd[0]);
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || out.size() > kMaxSubprocessThumbBytes) {
        return {};
    }
    return out;
}

RgbaImage extractVideoFrameLinux(std::string_view path_utf8, int32_t max_w, int32_t max_h) {
    const std::string ffmpeg_thumb = findInPath("ffmpegthumbnailer");
    const std::string ffmpeg = findInPath("ffmpeg");
    const std::string gst = findInPath("gst-launch-1.0");
    if (ffmpeg_thumb.empty() && ffmpeg.empty() && gst.empty()) return {};

    VideoDecodeSlot slot;
    const std::string path_str(path_utf8);
    const int32_t target_dim = std::max(max_w, max_h);

    if (!ffmpeg_thumb.empty()) {
        const std::string bytes = runCaptureStdout(
            ffmpeg_thumb,
            {"-i", path_str, "-o", "-", "-c", "png", "-s", std::to_string(target_dim), "-t", "10%"},
            kVideoThumbTimeoutMs);
        if (auto img = decodeImageMemory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), false); img.valid()) {
            return img.scaledToFit(max_w, max_h);
        }
    }
    if (!ffmpeg.empty()) {
        const std::string scale_filter =
            "scale='min(" + std::to_string(max_w) + ",iw)':'min(" +
            std::to_string(max_h) + ",ih)':force_original_aspect_ratio=decrease";
        std::string bytes = runCaptureStdout(
            ffmpeg,
            {"-v", "error", "-nostdin", "-ss", "00:00:01", "-i", path_str,
             "-frames:v", "1", "-vf", scale_filter, "-f", "image2pipe", "-vcodec", "png", "-"},
            kVideoThumbTimeoutMs);
        if (auto img = decodeImageMemory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), false); img.valid()) {
            return img.scaledToFit(max_w, max_h);
        }
        bytes = runCaptureStdout(
            ffmpeg,
            {"-v", "error", "-nostdin", "-i", path_str,
             "-frames:v", "1", "-vf", scale_filter, "-f", "image2pipe", "-vcodec", "png", "-"},
            kVideoThumbTimeoutMs);
        if (auto img = decodeImageMemory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), false); img.valid()) {
            return img.scaledToFit(max_w, max_h);
        }
    }
    if (!gst.empty()) {
        std::error_code ec;
        const std::string uri = pathToFileUri(std::filesystem::absolute(path_str, ec).string());
        const std::string bytes = runCaptureStdout(
            gst,
            {"-q", "playbin", "uri=" + uri, "flags=0x00000001",
             "audio-sink=fakesink", "text-sink=fakesink",
             "video-sink=videoflip method=automatic ! videoconvert ! video/x-raw ! pngenc snapshot=true compression-level=1 ! fdsink fd=1"},
            kVideoThumbTimeoutMs);
        if (auto img = decodeImageMemory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), false); img.valid()) {
            return img.scaledToFit(max_w, max_h);
        }
    }
    return {};
}

} // namespace

bool platformVideoAvailable() noexcept {
    return !findInPath("ffmpegthumbnailer").empty() ||
           !findInPath("ffmpeg").empty() ||
           !findInPath("gst-launch-1.0").empty();
}

ThumbnailDecodeResult platformThumbnailForFile(std::string_view path_utf8,
                                               int32_t max_w, int32_t max_h) {
    ThumbnailDecodeResult res{};
    if (auto cached = readFreeDesktopThumbnail(path_utf8, max_w, max_h); cached.valid()) {
        res.image = std::move(cached);
        res.source = ThumbnailSource::PlatformCache;
        return res;
    }
    if (isVideoExtension(path_utf8)) {
        if (auto vf = extractVideoFrameLinux(path_utf8, max_w, max_h); vf.valid()) {
            res.image = std::move(vf);
            res.source = ThumbnailSource::Decoded;
        }
    }
    return res;
}

} // namespace gauderio::ui::thumb_detail

#endif // !_WIN32 && !__APPLE__
