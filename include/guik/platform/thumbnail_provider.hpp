#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "guik/core/task_pool.hpp"

namespace gauderio::ui {

/// Owned RGBA8 bitmap used across thumbnail providers and AsyncThumbnailCache.
struct RgbaImage {
    int32_t width{0};
    int32_t height{0};
    std::vector<uint8_t> rgba;

    [[nodiscard]] bool valid() const noexcept {
        return width > 0 && height > 0 &&
               rgba.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
    [[nodiscard]] size_t byteSize() const noexcept { return rgba.size(); }

    /// Applies EXIF Orientation tag (1..8).
    [[nodiscard]] RgbaImage oriented(int exif_orientation) const;
    /// Scales image down to fit inside max_w x max_h preserving aspect ratio (never upscales).
    [[nodiscard]] RgbaImage scaledToFit(int32_t max_w, int32_t max_h) const;
};

enum class ThumbnailSource : uint8_t {
    None = 0,
    Decoded,        // Preview EXIF/RAW, WIC, ImageIO, WMF, AVFoundation, FFmpeg, stb_image, MuPDF...
    PlatformCache,  // Pre-existing OS thumbnail cache (Windows Shell / Linux FreeDesktop)
    DiskCache       // Optional IThumbnailDiskCache (e.g. thumbs.db in Open Music Catalog Phase 2)
};

struct ThumbnailRequest {
    std::string key;           // Unique cache key (UTF-8 path or custom URI e.g. "page:42:h1:r90")
    std::string file_path;     // Optional UTF-8 file path on disk (for SystemThumbnailProvider)
    int32_t max_width{256};
    int32_t max_height{256};
    uint64_t user_id{0};
    int32_t sub_index{0};      // Optional sub-item (e.g. PDF page or split-page halfIndex)
};

struct ThumbnailDecodeResult {
    RgbaImage image;
    ThumbnailSource source{ThumbnailSource::None};

    [[nodiscard]] bool ok() const noexcept { return image.valid(); }
};

/// Pluggable thumbnail decoder interface executed on background workers.
class IThumbnailProvider {
public:
    virtual ~IThumbnailProvider() = default;
    [[nodiscard]] virtual ThumbnailDecodeResult decode(const ThumbnailRequest& req,
                                                       const CancellationToken& cancel) = 0;
};

/// Optional persistent disk cache hook (e.g. SQLite thumbs.db in Open Music Catalog Phase 2).
class IThumbnailDiskCache {
public:
    virtual ~IThumbnailDiskCache() = default;
    [[nodiscard]] virtual std::optional<RgbaImage> lookup(std::string_view key) = 0;
    virtual void store(std::string_view key, const RgbaImage& image) = 0;
};

/// Default cross-platform native thumbnail provider for photos, RAW, HEIC, TIFF, and videos.
/// - Windows: EXIF IFD1 fast-path -> WIC DCT downscaling -> IShellItemImageFactory (THUMBNAILONLY)
///            -> Windows Media Foundation (seek ~1s / 10%) -> stb_image/TIFF fallback.
/// - macOS:   EXIF IFD1 fast-path -> ImageIO CGImageSource -> AVFoundation AVAssetImageGenerator
///            (seek ~1s / 10%) -> stb_image/TIFF fallback.
/// - Linux:   FreeDesktop thumbnail cache (Thumb::MTime checked) -> EXIF IFD1 fast-path ->
///            ffmpegthumbnailer/ffmpeg/gst-launch-1.0 (seek ~1s / 10%) -> stb_image/TIFF fallback.
/// Never falls back to blurry generic OS file-type icons.
class SystemThumbnailProvider : public IThumbnailProvider {
public:
    [[nodiscard]] ThumbnailDecodeResult decode(const ThumbnailRequest& req,
                                               const CancellationToken& cancel) override;

    [[nodiscard]] static ThumbnailDecodeResult thumbnailForFile(std::string_view path_utf8,
                                                                int32_t max_w, int32_t max_h);
    [[nodiscard]] static int readExifOrientationFromMemory(const uint8_t* data, size_t size) noexcept;
    [[nodiscard]] static int readExifOrientationFromFile(std::string_view path_utf8) noexcept;
    [[nodiscard]] static bool canDecodeDirectly(std::string_view path_utf8) noexcept;
    [[nodiscard]] static bool platformVideoThumbnailsAvailable() noexcept;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
