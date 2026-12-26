#pragma once

#include "guik/platform/thumbnail_provider.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gauderio::ui::thumb_detail {

[[nodiscard]] std::string extensionLower(std::string_view path_utf8);
[[nodiscard]] bool isVideoExtension(std::string_view path_utf8);
[[nodiscard]] bool fileExistsUtf8(std::string_view path_utf8);
[[nodiscard]] std::vector<uint8_t> readFilePrefix(std::string_view path_utf8, size_t max_bytes);
[[nodiscard]] std::vector<uint8_t> readAllFileBytes(std::string_view path_utf8, size_t max_bytes);

/// Decodes RGBA8 bytes via private static stb_image, optionally applying EXIF orientation.
[[nodiscard]] RgbaImage decodeImageMemory(const uint8_t* data, size_t size, bool apply_exif);
/// Decodes baseline TIFF 6.0 (uncompressed or PackBits, 8-bit Gray or RGB).
[[nodiscard]] RgbaImage decodeBaselineTiff(const uint8_t* data, size_t size, bool apply_exif);
/// Extracts embedded EXIF IFD1 JPEG thumbnail from header bytes (fast path for large JPEGs/RAWs).
[[nodiscard]] RgbaImage tryExtractEmbeddedExifThumbnail(std::string_view path_utf8,
                                                       int32_t max_w, int32_t max_h);
/// Decodes a file directly using internal stb_image / baseline TIFF decoders.
[[nodiscard]] RgbaImage decodeDirectFile(std::string_view path_utf8,
                                         int32_t max_w, int32_t max_h);

/// Platform-specific backend implemented in thumbnail_provider_{win32,mac,linux}.cpp/.mm.
[[nodiscard]] ThumbnailDecodeResult platformThumbnailForFile(std::string_view path_utf8,
                                                             int32_t max_w, int32_t max_h);
[[nodiscard]] bool platformVideoAvailable() noexcept;

} // namespace gauderio::ui::thumb_detail
