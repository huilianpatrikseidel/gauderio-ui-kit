#include "thumbnail_provider_internal.hpp"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_set>

#if defined(__clang__) || defined(__GNUC__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wunused-function"
#  pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#  pragma GCC diagnostic ignored "-Wsign-compare"
#  pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

// STRICT: STB_IMAGE_STATIC guarantees zero symbol collisions with app-local stb_image copies!
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "third_party/stb_image.h"

#if defined(__clang__) || defined(__GNUC__)
#  pragma GCC diagnostic pop
#endif

namespace gauderio::ui {

namespace {

std::filesystem::path pathFromUtf8(std::string_view utf8) {
    return std::filesystem::path(std::u8string_view(
        reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

uint16_t readU16(const uint8_t* p, bool le) noexcept {
    if (le) {
        return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    }
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t readU32(const uint8_t* p, bool le) noexcept {
    if (le) {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    }
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

struct ExifHeaderInfo {
    int orientation{1};
    uint32_t thumb_offset{0};
    uint32_t thumb_length{0};
    const uint8_t* tiff_base{nullptr};
    size_t tiff_size{0};
};

ExifHeaderInfo parseTiffExif(const uint8_t* tiff, size_t len) noexcept {
    ExifHeaderInfo info{};
    if (!tiff || len < 8) return info;
    bool le = false;
    if (tiff[0] == 'I' && tiff[1] == 'I') le = true;
    else if (tiff[0] == 'M' && tiff[1] == 'M') le = false;
    else return info;

    if (readU16(tiff + 2, le) != 42) return info;
    const uint32_t ifd0 = readU32(tiff + 4, le);
    if (ifd0 + 2 > len) return info;

    info.tiff_base = tiff;
    info.tiff_size = len;

    const uint16_t n0 = readU16(tiff + ifd0, le);
    size_t pos = ifd0 + 2;
    for (uint16_t i = 0; i < n0 && pos + 12 <= len; ++i, pos += 12) {
        const uint16_t tag = readU16(tiff + pos, le);
        const uint16_t type = readU16(tiff + pos + 2, le);
        const uint32_t count = readU32(tiff + pos + 4, le);
        if (tag == 0x0112 && type == 3 && count >= 1) {
            const int v = static_cast<int>(readU16(tiff + pos + 8, le));
            info.orientation = (v >= 1 && v <= 8) ? v : 1;
        }
    }

    // Check IFD1 pointer immediately after IFD0 entries for embedded JPEG thumbnail (0x0201 / 0x0202).
    if (pos + 4 <= len) {
        const uint32_t ifd1 = readU32(tiff + pos, le);
        if (ifd1 != 0 && ifd1 + 2 <= len) {
            const uint16_t n1 = readU16(tiff + ifd1, le);
            size_t p1 = ifd1 + 2;
            uint32_t joff = 0;
            uint32_t jlen = 0;
            for (uint16_t i = 0; i < n1 && p1 + 12 <= len; ++i, p1 += 12) {
                const uint16_t tag = readU16(tiff + p1, le);
                const uint16_t type = readU16(tiff + p1 + 2, le);
                const uint32_t count = readU32(tiff + p1 + 4, le);
                if (tag == 0x0201 && (type == 4 || type == 3) && count >= 1) {
                    joff = (type == 4) ? readU32(tiff + p1 + 8, le) : readU16(tiff + p1 + 8, le);
                } else if (tag == 0x0202 && (type == 4 || type == 3) && count >= 1) {
                    jlen = (type == 4) ? readU32(tiff + p1 + 8, le) : readU16(tiff + p1 + 8, le);
                }
            }
            if (joff > 0 && jlen > 64 && static_cast<size_t>(joff) + jlen <= len) {
                const uint8_t* jpg = tiff + joff;
                if (jpg[0] == 0xFF && jpg[1] == 0xD8) {
                    info.thumb_offset = joff;
                    info.thumb_length = jlen;
                }
            }
        }
    }
    return info;
}

ExifHeaderInfo parseExifFromMemory(const uint8_t* data, size_t size) noexcept {
    if (!data || size < 12) return {};
    if ((data[0] == 'I' && data[1] == 'I') || (data[0] == 'M' && data[1] == 'M')) {
        return parseTiffExif(data, size);
    }
    if (data[0] != 0xFF || data[1] != 0xD8) return {};

    size_t pos = 2;
    while (pos + 4 <= size) {
        if (data[pos] != 0xFF) break;
        while (pos < size && data[pos] == 0xFF) ++pos;
        if (pos >= size) break;
        const uint8_t marker = data[pos++];
        if (marker == 0xD9 || marker == 0xDA) break;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;

        if (pos + 2 > size) break;
        const uint16_t seg_len = readU16(data + pos, false);
        if (seg_len < 2 || pos + seg_len > size) break;

        if (marker == 0xE1 && seg_len >= 16) {
            const uint8_t* payload = data + pos + 2;
            const size_t payload_len = seg_len - 2;
            if (payload_len > 6 && std::memcmp(payload, "Exif\0\0", 6) == 0) {
                return parseTiffExif(payload + 6, payload_len - 6);
            }
        }
        pos += seg_len;
    }
    return {};
}

bool decodePackBitsRow(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len) noexcept {
    size_t si = 0;
    size_t di = 0;
    while (si < src_len && di < dst_len) {
        const int8_t n = static_cast<int8_t>(src[si++]);
        if (n >= 0) {
            const size_t count = static_cast<size_t>(n) + 1u;
            if (si + count > src_len || di + count > dst_len) return false;
            std::memcpy(dst + di, src + si, count);
            si += count;
            di += count;
        } else if (n != -128) {
            const size_t count = static_cast<size_t>(1 - static_cast<int>(n));
            if (si >= src_len || di + count > dst_len) return false;
            std::memset(dst + di, src[si++], count);
            di += count;
        }
    }
    return di == dst_len;
}

} // namespace

RgbaImage RgbaImage::oriented(int exif_orientation) const {
    if (!valid() || exif_orientation <= 1 || exif_orientation > 8) return *this;
    const bool swap_dims = (exif_orientation >= 5 && exif_orientation <= 8);
    RgbaImage out;
    out.width = swap_dims ? height : width;
    out.height = swap_dims ? width : height;
    out.rgba.resize(rgba.size());

    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            int32_t dx = x;
            int32_t dy = y;
            switch (exif_orientation) {
                case 2: dx = width - 1 - x; dy = y; break;
                case 3: dx = width - 1 - x; dy = height - 1 - y; break;
                case 4: dx = x; dy = height - 1 - y; break;
                case 5: dx = y; dy = x; break;
                case 6: dx = height - 1 - y; dy = x; break;
                case 7: dx = height - 1 - y; dy = width - 1 - x; break;
                case 8: dx = y; dy = width - 1 - x; break;
                default: break;
            }
            const size_t src_off = (static_cast<size_t>(y) * width + x) * 4u;
            const size_t dst_off = (static_cast<size_t>(dy) * out.width + dx) * 4u;
            std::memcpy(&out.rgba[dst_off], &rgba[src_off], 4u);
        }
    }
    return out;
}

RgbaImage RgbaImage::scaledToFit(int32_t max_w, int32_t max_h) const {
    if (!valid() || max_w <= 0 || max_h <= 0) return {};
    if (width <= max_w && height <= max_h) return *this;

    const double scale = std::min(static_cast<double>(max_w) / static_cast<double>(width),
                                  static_cast<double>(max_h) / static_cast<double>(height));
    const int32_t dst_w = std::max(1, static_cast<int32_t>(std::lround(width * scale)));
    const int32_t dst_h = std::max(1, static_cast<int32_t>(std::lround(height * scale)));

    RgbaImage out;
    out.width = dst_w;
    out.height = dst_h;
    out.rgba.resize(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4u);

    const double x_ratio = static_cast<double>(width) / static_cast<double>(dst_w);
    const double y_ratio = static_cast<double>(height) / static_cast<double>(dst_h);

    if (x_ratio >= 2.0 || y_ratio >= 2.0) {
        // Box/area averaging for crisp downsampling without aliasing/moiré.
        for (int32_t dy = 0; dy < dst_h; ++dy) {
            const int32_t y0 = std::clamp(static_cast<int32_t>(dy * y_ratio), 0, height - 1);
            const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil((dy + 1) * y_ratio)), y0 + 1, height);
            for (int32_t dx = 0; dx < dst_w; ++dx) {
                const int32_t x0 = std::clamp(static_cast<int32_t>(dx * x_ratio), 0, width - 1);
                const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil((dx + 1) * x_ratio)), x0 + 1, width);
                uint64_t sr = 0, sg = 0, sb = 0, sa = 0, count = 0;
                for (int32_t sy = y0; sy < y1; ++sy) {
                    const size_t row_off = static_cast<size_t>(sy) * static_cast<size_t>(width) * 4u;
                    for (int32_t sx = x0; sx < x1; ++sx) {
                        const size_t off = row_off + static_cast<size_t>(sx) * 4u;
                        sr += rgba[off + 0];
                        sg += rgba[off + 1];
                        sb += rgba[off + 2];
                        sa += rgba[off + 3];
                        ++count;
                    }
                }
                const size_t dst_off = (static_cast<size_t>(dy) * dst_w + dx) * 4u;
                out.rgba[dst_off + 0] = static_cast<uint8_t>(sr / count);
                out.rgba[dst_off + 1] = static_cast<uint8_t>(sg / count);
                out.rgba[dst_off + 2] = static_cast<uint8_t>(sb / count);
                out.rgba[dst_off + 3] = static_cast<uint8_t>(sa / count);
            }
        }
    } else {
        // Bilinear sampling for small reductions (< 2x).
        for (int32_t dy = 0; dy < dst_h; ++dy) {
            const double sy = std::max(0.0, (dy + 0.5) * y_ratio - 0.5);
            const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(sy)), 0, height - 1);
            const int32_t y1 = std::min(y0 + 1, height - 1);
            const double wy = sy - y0;
            for (int32_t dx = 0; dx < dst_w; ++dx) {
                const double sx = std::max(0.0, (dx + 0.5) * x_ratio - 0.5);
                const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(sx)), 0, width - 1);
                const int32_t x1 = std::min(x0 + 1, width - 1);
                const double wx = sx - x0;

                const size_t p00 = (static_cast<size_t>(y0) * width + x0) * 4u;
                const size_t p10 = (static_cast<size_t>(y0) * width + x1) * 4u;
                const size_t p01 = (static_cast<size_t>(y1) * width + x0) * 4u;
                const size_t p11 = (static_cast<size_t>(y1) * width + x1) * 4u;
                const size_t dst_off = (static_cast<size_t>(dy) * dst_w + dx) * 4u;
                for (int c = 0; c < 4; ++c) {
                    const double top = rgba[p00 + c] * (1.0 - wx) + rgba[p10 + c] * wx;
                    const double bot = rgba[p01 + c] * (1.0 - wx) + rgba[p11 + c] * wx;
                    out.rgba[dst_off + c] = static_cast<uint8_t>(std::clamp(std::lround(top * (1.0 - wy) + bot * wy), 0l, 255l));
                }
            }
        }
    }
    return out;
}

namespace thumb_detail {

std::string extensionLower(std::string_view path_utf8) {
    const size_t slash = path_utf8.find_last_of("/\\");
    const size_t dot = path_utf8.rfind('.');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
        return {};
    }
    std::string ext(path_utf8.substr(dot + 1));
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool isVideoExtension(std::string_view path_utf8) {
    static const std::unordered_set<std::string> kVideos = {
        "mp4", "mov", "m4v", "3gp", "3g2", "qt",
        "mkv", "webm", "avi", "wmv", "asf", "flv",
        "mts", "m2ts", "mpg", "mpeg", "vob", "rm", "ogv", "divx"
    };
    return kVideos.contains(extensionLower(path_utf8));
}

bool fileExistsUtf8(std::string_view path_utf8) {
    if (path_utf8.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(pathFromUtf8(path_utf8), ec) &&
           std::filesystem::is_regular_file(pathFromUtf8(path_utf8), ec);
}

std::vector<uint8_t> readFilePrefix(std::string_view path_utf8, size_t max_bytes) {
    std::ifstream in(pathFromUtf8(path_utf8), std::ios::binary);
    if (!in.is_open()) return {};
    std::vector<uint8_t> buf(max_bytes);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(max_bytes));
    const auto got = static_cast<size_t>(std::max<std::streamsize>(0, in.gcount()));
    buf.resize(got);
    return buf;
}

std::vector<uint8_t> readAllFileBytes(std::string_view path_utf8, size_t max_bytes) {
    std::ifstream in(pathFromUtf8(path_utf8), std::ios::binary | std::ios::ate);
    if (!in.is_open()) return {};
    const auto sz = in.tellg();
    if (sz <= 0 || static_cast<size_t>(sz) > max_bytes) return {};
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) return {};
    return buf;
}

RgbaImage decodeImageMemory(const uint8_t* data, size_t size, bool apply_exif) {
    if (!data || size == 0 || size > static_cast<size_t>(INT_MAX)) return {};
    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &comp, 4);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        return {};
    }
    RgbaImage img;
    img.width = w;
    img.height = h;
    img.rgba.assign(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    stbi_image_free(pixels);
    if (apply_exif) {
        const int orient = SystemThumbnailProvider::readExifOrientationFromMemory(data, size);
        if (orient != 1) return img.oriented(orient);
    }
    return img;
}

RgbaImage decodeBaselineTiff(const uint8_t* data, size_t size, bool apply_exif) {
    if (!data || size < 8) return {};
    const bool le = (data[0] == 'I' && data[1] == 'I');
    const bool be = (data[0] == 'M' && data[1] == 'M');
    if (!le && !be) return {};
    if (readU16(data + 2, le) != 42) return {};
    const uint32_t ifd_off = readU32(data + 4, le);
    if (ifd_off + 2 > size) return {};

    uint32_t w = 0, h = 0;
    uint16_t samples = 1, bits = 8, compression = 1, photo = 1;
    int orient = 1;
    std::vector<uint32_t> strip_offsets, strip_counts;
    uint32_t rows_per_strip = 0;

    auto readValArray = [&](size_t epos, uint16_t type, uint32_t count) -> std::vector<uint32_t> {
        std::vector<uint32_t> vals;
        const size_t elem_sz = (type == 3) ? 2u : 4u;
        const size_t total = static_cast<size_t>(count) * elem_sz;
        const size_t base = (total <= 4u) ? (epos + 8u) : static_cast<size_t>(readU32(data + epos + 8u, le));
        if (base + total > size) return vals;
        vals.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            vals.push_back((type == 3) ? readU16(data + base + i * 2u, le)
                                       : readU32(data + base + i * 4u, le));
        }
        return vals;
    };

    const uint16_t n = readU16(data + ifd_off, le);
    size_t pos = ifd_off + 2;
    for (uint16_t i = 0; i < n && pos + 12 <= size; ++i, pos += 12) {
        const uint16_t tag = readU16(data + pos, le);
        const uint16_t type = readU16(data + pos + 2, le);
        const uint32_t count = readU32(data + pos + 4, le);
        const uint32_t val = (type == 3) ? readU16(data + pos + 8, le) : readU32(data + pos + 8, le);
        switch (tag) {
            case 256: w = val; break;
            case 257: h = val; break;
            case 258: bits = static_cast<uint16_t>(count == 1 ? val : readValArray(pos, type, 1)[0]); break;
            case 259: compression = static_cast<uint16_t>(val); break;
            case 262: photo = static_cast<uint16_t>(val); break;
            case 273: strip_offsets = readValArray(pos, type, count); break;
            case 274: orient = static_cast<int>(val); break;
            case 277: samples = static_cast<uint16_t>(val); break;
            case 278: rows_per_strip = val; break;
            case 279: strip_counts = readValArray(pos, type, count); break;
            default: break;
        }
    }

    if (w == 0 || h == 0 || bits != 8 || (samples != 1 && samples != 3 && samples != 4) ||
        (compression != 1 && compression != 32773) || strip_offsets.empty() ||
        strip_offsets.size() != strip_counts.size()) {
        return {};
    }
    if (rows_per_strip == 0) rows_per_strip = h;

    const size_t row_bytes = static_cast<size_t>(w) * samples;
    RgbaImage img;
    img.width = static_cast<int32_t>(w);
    img.height = static_cast<int32_t>(h);
    img.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

    std::vector<uint8_t> strip_buf;
    uint32_t cur_row = 0;
    for (size_t s = 0; s < strip_offsets.size() && cur_row < h; ++s) {
        const uint32_t off = strip_offsets[s];
        const uint32_t cnt = strip_counts[s];
        if (static_cast<size_t>(off) + cnt > size) return {};
        const uint32_t s_rows = std::min(rows_per_strip, h - cur_row);
        const size_t expected = static_cast<size_t>(s_rows) * row_bytes;
        const uint8_t* src_rows = nullptr;
        if (compression == 1) {
            if (cnt < expected) return {};
            src_rows = data + off;
        } else {
            strip_buf.resize(expected);
            if (!decodePackBitsRow(data + off, cnt, strip_buf.data(), expected)) return {};
            src_rows = strip_buf.data();
        }
        for (uint32_t r = 0; r < s_rows; ++r) {
            const uint8_t* sr = src_rows + static_cast<size_t>(r) * row_bytes;
            uint8_t* dr = img.rgba.data() + static_cast<size_t>(cur_row + r) * static_cast<size_t>(w) * 4u;
            for (uint32_t x = 0; x < w; ++x) {
                if (samples == 1) {
                    const uint8_t g = (photo == 0) ? static_cast<uint8_t>(255u - sr[x]) : sr[x];
                    dr[x * 4 + 0] = g;
                    dr[x * 4 + 1] = g;
                    dr[x * 4 + 2] = g;
                    dr[x * 4 + 3] = 255u;
                } else {
                    dr[x * 4 + 0] = sr[x * samples + 0];
                    dr[x * 4 + 1] = sr[x * samples + 1];
                    dr[x * 4 + 2] = sr[x * samples + 2];
                    dr[x * 4 + 3] = (samples == 4) ? sr[x * samples + 3] : 255u;
                }
            }
        }
        cur_row += s_rows;
    }
    if (apply_exif && orient != 1) return img.oriented(orient);
    return img;
}

RgbaImage tryExtractEmbeddedExifThumbnail(std::string_view path_utf8,
                                          int32_t max_w, int32_t max_h) {
    const std::string ext = extensionLower(path_utf8);
    if (ext != "jpg" && ext != "jpeg" && ext != "jpe" && ext != "tif" && ext != "tiff" &&
        ext != "dng" && ext != "cr2" && ext != "nef" && ext != "arw") {
        return {};
    }
    // 256 KiB covers EXIF APP1 + IFD1 embedded JPEG thumbnails on modern cameras without reading 50 MP!
    const auto header = readFilePrefix(path_utf8, 256u * 1024u);
    if (header.size() < 16) return {};
    const ExifHeaderInfo exif = parseExifFromMemory(header.data(), header.size());
    if (!exif.tiff_base || exif.thumb_length == 0) return {};

    RgbaImage thumb = decodeImageMemory(exif.tiff_base + exif.thumb_offset, exif.thumb_length, false);
    if (!thumb.valid()) return {};
    if (exif.orientation != 1) thumb = thumb.oriented(exif.orientation);

    // Accept embedded preview only if it is crisp enough for the requested tile size.
    const int32_t min_needed = std::max(64, (std::max(max_w, max_h) * 3) / 4);
    if (std::max(thumb.width, thumb.height) < min_needed) return {};
    return thumb.scaledToFit(max_w, max_h);
}

RgbaImage decodeDirectFile(std::string_view path_utf8, int32_t max_w, int32_t max_h) {
    const std::string ext = extensionLower(path_utf8);
    const auto bytes = readAllFileBytes(path_utf8, 512u * 1024u * 1024u);
    if (bytes.empty()) return {};
    RgbaImage img;
    if (ext == "tif" || ext == "tiff") {
        img = decodeBaselineTiff(bytes.data(), bytes.size(), true);
    } else {
        img = decodeImageMemory(bytes.data(), bytes.size(), true);
    }
    if (!img.valid()) return {};
    return img.scaledToFit(max_w, max_h);
}

} // namespace thumb_detail

int SystemThumbnailProvider::readExifOrientationFromMemory(const uint8_t* data, size_t size) noexcept {
    return parseExifFromMemory(data, size).orientation;
}

int SystemThumbnailProvider::readExifOrientationFromFile(std::string_view path_utf8) noexcept {
    const auto prefix = thumb_detail::readFilePrefix(path_utf8, 131072u);
    return readExifOrientationFromMemory(prefix.data(), prefix.size());
}

bool SystemThumbnailProvider::canDecodeDirectly(std::string_view path_utf8) noexcept {
    static const std::unordered_set<std::string> kDirect = {
        "jpg", "jpeg", "jpe", "png", "bmp", "gif", "tga", "psd", "pnm", "ppm", "pgm", "tif", "tiff"
    };
    return kDirect.contains(thumb_detail::extensionLower(path_utf8));
}

bool SystemThumbnailProvider::platformVideoThumbnailsAvailable() noexcept {
    return thumb_detail::platformVideoAvailable();
}

ThumbnailDecodeResult SystemThumbnailProvider::thumbnailForFile(std::string_view path_utf8,
                                                                int32_t max_w, int32_t max_h) {
    ThumbnailDecodeResult res{};
    if (max_w <= 0 || max_h <= 0 || !thumb_detail::fileExistsUtf8(path_utf8)) {
        return res;
    }

    // 1. Ultra-fast EXIF IFD1 embedded JPEG preview path (avoids decoding 50 MP JPEGs/RAWs).
    if (!thumb_detail::isVideoExtension(path_utf8)) {
        if (auto emb = thumb_detail::tryExtractEmbeddedExifThumbnail(path_utf8, max_w, max_h); emb.valid()) {
            res.image = std::move(emb);
            res.source = ThumbnailSource::Decoded;
            return res;
        }
    }

    // 2. Native OS downsampling / video frame extraction (WIC/Shell/WMF, ImageIO/AVFoundation, FreeDesktop/FFmpeg).
    res = thumb_detail::platformThumbnailForFile(path_utf8, max_w, max_h);
    if (res.ok()) {
        if (res.image.width > max_w || res.image.height > max_h) {
            res.image = res.image.scaledToFit(max_w, max_h);
        }
        return res;
    }

    // 3. Deterministic internal fallback (private static stb_image + baseline TIFF).
    if (canDecodeDirectly(path_utf8)) {
        if (auto direct = thumb_detail::decodeDirectFile(path_utf8, max_w, max_h); direct.valid()) {
            res.image = std::move(direct);
            res.source = ThumbnailSource::Decoded;
            return res;
        }
    }

    return {};
}

ThumbnailDecodeResult SystemThumbnailProvider::decode(const ThumbnailRequest& req,
                                                      const CancellationToken& cancel) {
    if (cancel.isCancelled()) return {};
    const std::string_view path = req.file_path.empty() ? std::string_view(req.key) : std::string_view(req.file_path);
    return thumbnailForFile(path, req.max_width, req.max_height);
}

} // namespace gauderio::ui
