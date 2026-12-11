#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "guik/core/types.hpp"

namespace gauderio::ui {

struct RasterizedIcon {
    int32_t width{0};
    int32_t height{0};
    std::vector<uint8_t> rgba; // Premultiplied RGBA8 (white mask for monochrome icons)
};

/// Lightweight antialiased vector icon rasterizer + LRU cache.
/// Rasterizes centralized embedded SVG icons & inline SVG path/shape primitives cleanly at any HiDPI resolution.
class SvgAssetCache {
public:
    explicit SvgAssetCache(size_t max_entries = 256) : max_entries_(max_entries) {}

    [[nodiscard]] const RasterizedIcon& getOrRasterize(std::string_view icon_name_or_svg,
                                                       int32_t pixel_size);

    [[nodiscard]] static bool hasIcon(std::string_view name) noexcept;
    [[nodiscard]] static std::span<const std::string_view> availableIcons() noexcept;

    void clear() { cache_.clear(); }
    [[nodiscard]] size_t cachedCount() const noexcept { return cache_.size(); }

private:
    RasterizedIcon rasterizeSvgDocument(std::string_view svg, int32_t sz);
    RasterizedIcon rasterizeBuiltIn(std::string_view name, int32_t sz);

    size_t max_entries_{256};
    std::unordered_map<std::string, RasterizedIcon> cache_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
